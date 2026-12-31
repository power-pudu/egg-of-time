/* System Settings menu: language, window mode, layout, internal resolution, aspect ratio, framerate, V-Sync, graphics
 * filter, shader (listed when mods/shaders has some; the footer shows the chosen one's path), mods (display.c holds and applies them), and the Controls page (controls.c). SELECT opens it from the game's Game Settings screen (the button
 * single screen mode relabels "System settings"), the title screen's menu or while the field is paused, and F1 opens it
 * anywhere (the game runs on meanwhile, without the keys); B, SELECT or F1 closes it, and so does the game leaving that place (the title idling into the intro, say). Closed
 * from the pause, it also presses START for the game, which ends the pause. Up/Down pick a setting,
 * Left/Right change it (held: repeats); changes apply at once. Choosing a language other than the one the game
 * runs in asks whether to restart the game now (Left/Right pick Yes or No, A confirms, B is No): Yes powers the
 * game on again in it (RT_STATE_REBOOT), No leaves it for the next start. Up to ROWS_SHOWN rows fit; beyond them the list
 * scrolls with the cursor, and arrows in the header show which way more rows lie.
 *
 * A on Dump graphics asks whether to save every sprite and background as PNG files (gfx_dump.c), which takes a
 * while; Yes starts the dump on its own thread. While it runs, the menu shows its progress and the time left (from
 * the pace so far); the menu can be closed meanwhile, and the message box says when the dump is done. Dump audio
 * does the same with every sound effect and sample, as WAV files (sound_dump.c); one dump runs at a time.
 *
 * A on RetroAchievements opens its login page (cheevos.c): the player's name and password, typed with the keyboard
 * (or the system's on-screen keyboard) after A on their row, Enter or Esc ending the typing, and Log in; once logged
 * in, the name, Log out and the game's achievements, unlocked ones first, each with its badge (cheevos_badge, blank
 * while it downloads), title, points and description; Left/Right turn a page. The password shows as stars and is
 * forgotten once sent. B or SELECT goes back. Logged out, Log in is followed by Egg of Time's own achievements
 * (local_achievements.c): a heading with how many are unlocked, Reset (A, then Yes or No to confirm; any other key
 * keeps them) and the 31, drawn like RetroAchievements' (locked ones greyed here).
 *
 * A on Connect Steam version (after Language) opens its page: Steam version path, Connected! once a Steam copy of the
 * game is found (in Steam's libraries, or the folder eggoftime.ini names), else A opens the system's folder picker to
 * point at one; once connected, what the copy is used for (display.c's SET_STEAMS), each Yes or No, and with Use
 * Steam translation the translation, among those the copy holds. B or SELECT goes back to the settings.
 *
 * A on Audio settings (after Language) opens its page: the Master, Music and Effects volumes as sliders, 5% a press of
 * Left/Right and 10% a repeat while held, stopping at the ends. The touch screen lists them in its Sound section
 * instead. B or SELECT goes back to the settings.
 *
 * A on Cheats opens their page: the EXP and TP multipliers and Infinite HP, MP and money (cheats.c), changed with Left/Right
 * like the settings; B or SELECT goes back to the settings.
 *
 * A on Controls opens the button mapping: a row per DS button, fast forward and the save state slots, with its
 * keyboard key and gamepad button. Left/Right pick the key or the button, A waits for the new one (controls_capture);
 * the Button icons row picks the icons the texts show for the buttons (Auto: the family of the pad in use), and a
 * last row restores the defaults; B or SELECT goes back to the settings. After a rebinding, input is kept from the
 * menu until every key is released, so the new key does not act on the menu.
 *
 * The look follows the game's Game Settings screen, drawn by the runtime so it is the same wherever the menu
 * opens: a striped dark backdrop, light bevelled bars (header, footer), dark bevelled buttons, the
 * highlighted row's label lit and its value framed in the game's cursor teal. */
#include <SDL3/SDL.h>

#include "cheevos.h"
#include "controls.h"
#include "display.h"
#include "gfx_dump.h"
#include "local_achievements.h"
#include "modern_menu.h"
#include "resume.h"
#include "rt.h"
#include "sound_dump.h"
#include "single_screen.h"
#include "steam_edges.h"
#include "steam_text.h"
#include "system_menu.h"
#include "touch_menu.h"
#include "ui_font.h"
#include "ui_panel.h"
#include "ui_text.h"
#include "video.h"
#include "vpad.h"

#define REPEAT_DELAY_MS 400
#define REPEAT_MS 110
#define RESUME_MS 100 /* START held for the game after closing from the pause */

#define ROW_STEAM SET_COUNT /* listed after Language (page_rows) */
#define ROW_CONTROLS (SET_COUNT + 1) /* after the display settings */
#define ROW_CHEATS (SET_COUNT + 2)
#define ROW_CHEEVOS (SET_COUNT + 3)
#define ROW_DUMP (SET_COUNT + 4)
#define ROW_DUMP_AUDIO (SET_COUNT + 5)
#define ROW_STEAM_PATH (SET_COUNT + 6) /* the Connect Steam version page's first row */
#define ROW_QUIT (SET_COUNT + 7)   /* Quit to title */
#define ROW_EXIT (SET_COUNT + 8)   /* Exit game: the last row */
#define ROW_AUDIO (SET_COUNT + 9)  /* listed after Language (page_rows) */
#define ROW_PAD_EDIT (SET_COUNT + 10) /* Customize: the last of the touch pad's */
#define ROW_COUNT (SET_COUNT + 11)
#define ROW_ICONS CTL_COUNT        /* the Controls page's button icons, Left/Right to change */
#define ROW_RESET (CTL_COUNT + 1) /* the Controls page's last row */
#define ROWS_SHOWN 8        /* between the header and the footer */
#define CH_SLOT 2           /* rows an achievement takes on the RetroAchievements page */
#define CH_PAGE (ROWS_SHOWN / CH_SLOT - 1)

static const char *const descriptions[ROW_COUNT] = {
    [SET_LANGUAGE] = "Game text. Applies at the next start.",
    [SET_LANGUAGE_JP] = "Game text. Applies at the next start.",
    [SET_WINDOW] = "How the game window is shown.",
    [SET_LAYOUT] = "Which screens are shown, and how.",
#ifdef __ANDROID__
    [SET_SECOND] = "A TV or second screen: the bottom screen, the game (the phone shows the bottom screen and the pad), or the top screen (the bottom stays here).",
#else
    [SET_SECOND] = "The other screen in its own window.",
#endif
    [SET_RESOLUTION] = "Size the screens are drawn at.",
    [SET_ASPECT] = "Wider shows more of the world.",
    [SET_ZOOM] = "More of the world, at a smaller scale.",
    [SET_ZOOM_UI] = "Text boxes zoom out too, or keep their size.",
    [SET_FILL] = "Repeat small rooms' tiles beside them.",
    [SET_STEAM] = "Room sides as the Steam release draws them.",
    [SET_STEAM_ACHIEVEMENTS] = "Endings seen unlock Steam achievements.",
    [SET_STEAM_MOVIES] = "Steam release's cutscenes, in HD.",
    [SET_STEAM_MUSIC] = "Steam release's music.",
    [SET_STEAM_SOUNDS] = "Steam release's sound effects.",
    [SET_STEAM_TEXT] = "Steam release's text. Applies at next start.",
    [SET_STEAM_LANG] = "Steam text language. Applies at next start.",
    [ROW_STEAM] = "Use your copy of the Steam release.",
    [ROW_STEAM_PATH] = "Where the Steam release's resources.bin is.",
    [SET_MINIMAP] = "The bottom screen's map, at the top left.",
    [SET_MINIMAP_SIZE] = "How much of the screen the map takes.",
    [SET_MINIMAP_BG] = "Behind the map: its parchment or a shadow.",
    [SET_FRAMERATE] = "Frames shown per second. Game: 60.",
    [SET_VSYNC] = "Waits for the display: no tearing.",
    [SET_FRAMESKIP] = "Undrawn frames: full speed on slow phones.",
    [SET_FILTER] = "How the pixels are scaled up.",
    [SET_SHADER] = "RetroArch shaders in mods/shaders.",
    [SET_COLOR] = "Deepens colors toward the SNES.",
    [SET_MODS] = "Replacement movies, music and sounds.",
    [SET_FONT_BIG] = "Letter height of the big font's font file.",
    [SET_FONT_SMALL] = "Letter height of the small font's font file.",
    [SET_FF_MUSIC] = "Normal speed may delay music cues.",
    [SET_FF_SOUND] = "Music only mutes sound effects.",
    [SET_SKIP_LOGOS] = "Starts at the intro movie, without the logos.",
    [SET_SKIP_MOVIE] = "Starts at the title screen, without the movie.",
    [SET_TITLE_DEMO] = "What plays when the title screen is left alone.",
    [SET_RESUME] = "Saves where you were to resume at the next start. Off: always the title screen.",
    [SET_DISCORD] = "Shows the area, era and party on your Discord profile while Discord runs.",
    [SET_UI_STYLE] = "The look of the game's menus and of this one.",
    [SET_UI_ICONS] = "The icons of the SNES menu.",
    [SET_UI_OPACITY] = "How solid the panels of the menus and texts are.",
    [SET_UI_CLOCK] = "The clock behind the menus moves.",
    [SET_UI_ELEMENTS] = "How lightning, water, fire and shadow are shown.",
    [SET_PAD_LAYOUT] = "The look of the touch buttons.",
    [ROW_PAD_EDIT] = "Move and resize each touch button.",
    [SET_PAD_SIZE] = "How big the touch buttons are.",
    [SET_PAD_OPACITY] = "How solid the touch buttons are drawn.",
    [SET_PAD_SAVE] = "A touch button that saves a state, as F5.",
    [SET_PAD_LOAD] = "A touch button that loads the state, as F7.",
    [SET_PAD_MENU] = "A touch button that opens this menu.",
    [SET_PAD_FF] = "A touch button held for fast forward.",
    [SET_VOL_MASTER] = "Everything: music, effects and cutscenes.",
    [SET_VOL_MUSIC] = "Music and cutscenes.",
    [SET_VOL_EFFECTS] = "Sound effects, the menus' too.",
    [SET_CHEAT_EXP] = "Multiplies the EXP won in battle.",
    [SET_CHEAT_TP] = "Multiplies the TP won in battle.",
    [SET_CHEAT_HP] = "Keeps the party's HP at its maximum.",
    [SET_CHEAT_MP] = "Keeps the party's MP at its maximum.",
    [SET_CHEAT_GOLD] = "Keeps the gold at 9,999,999.",
    [SET_CHEAT_TURNS] = "Enemies wait while you choose a command.",
    [SET_CHEAT_ENCOUNTERS] = "Field enemies don't start battles. Bosses still do.",
    [ROW_AUDIO] = "Volume of the music and sound effects.",
    [ROW_CONTROLS] = "Keyboard keys and gamepad buttons.",
    [ROW_CHEATS] = "EXP and TP multipliers, infinite HP, MP, money, turn-based battles.",
    [ROW_CHEEVOS] = "Achievements, here or on retroachievements.org.",
    [ROW_DUMP] = "Saves the graphics for mods, as PNG.",
    [ROW_DUMP_AUDIO] = "Saves the sounds for mods, as WAV.",
    [ROW_QUIT] = "Back to the title screen. Deletes the resume point.",
    [ROW_EXIT] = "Closes the game. Saves the resume point.",
};

enum { CONFIRM_NONE, CONFIRM_LANGUAGE, CONFIRM_DUMP, CONFIRM_DUMP_AUDIO };

static int place, cursor; /* place: where it was opened (SS_MENU_*), SS_MENU_NONE when closed */
static SDL_AtomicInt open_now; /* place != SS_MENU_NONE, for the game thread */
#define PLACE_ANY 0x100 /* opened with F1 where the game offers no place: the game's moving on does not close it */
static int f1_pressed; /* F1 since the last input */
static int top;           /* the first row shown (rows: the shown settings, in order) */
static int cheats_page, steam_page, audio_page, settings_cursor, settings_top; /* the Cheats, Connect Steam version and Audio settings pages, and the settings' row and top to go back to */
static int confirm, yes;  /* the question open (CONFIRM_*); Yes is chosen */
static int quit_asked;    /* A on Quit to title or Exit game asked to confirm: Yes quits, No keeps playing */
static Uint64 dump_since; /* when the graphics or audio dump started */
static int controls_page, ctl_cursor, ctl_pad, ctl_top; /* ctl_pad: the gamepad column is chosen */
static int cheevos_page, ch_cursor, ch_top; /* the RetroAchievements page, its row and the first row shown */
static int typing;                  /* the text field typed in (CH_NAME, CH_PASSWORD; 0: none) */
static char ch_name[64], ch_password[256];
static int released_wait; /* a rebinding or typing ended: the menu ignores input until every key is released */
static uint32_t prev_keys, blocked; /* blocked: held since the menu closed, kept from the game until released */
static Uint64 repeat_at, resume_until;
static int repeating; /* this frame's Left/Right is a held key's repeat */

/* A volume: a slider, which stops at its ends. */
static int is_volume(int i) { return i >= SET_AUDIOS && i < SET_STEAMS; }

/* The rows of the page shown: the cheats on the Cheats page, the Steam version's and the volumes on theirs, else the settings and
 * the actions after them. */
static int row_shown(int i) {
    if (cheats_page) return i >= SET_CHEATS && i < SET_COUNT;
    if (audio_page) return is_volume(i);
    if (steam_page) return i == ROW_STEAM_PATH || (i >= SET_STEAMS && i < SET_CHEATS && display_setting_shown(i));
    if (i == ROW_PAD_EDIT) return vpad_enabled();
    return (i >= SET_COUNT && i != ROW_STEAM_PATH) || (i < SET_AUDIOS && display_setting_shown(i));
}

/* The page's rows in the order listed (Audio settings, or by touch the volumes themselves, then Connect Steam
 * version right after Language); returns how many. */
static int page_rows(int *rows) {
    int n = 0;
    if (steam_page) rows[n++] = ROW_STEAM_PATH;
    for (int i = 0; i < ROW_COUNT; i++) {
        if (i == ROW_STEAM || i == ROW_STEAM_PATH || i == ROW_AUDIO || !row_shown(i)) continue;
        rows[n++] = i;
        if (cheats_page || steam_page || audio_page || (i != SET_LANGUAGE && i != SET_LANGUAGE_JP)) continue;
        for (int v = SET_AUDIOS; v < SET_STEAMS; v++) rows[n++] = v;
        rows[n++] = ROW_STEAM;
    }
    return n;
}

/* The cursor moved by dir rows within its section, wrapping (the sections are chosen on the left). */
static void cursor_step(int dir) {
    int all[ROW_COUNT], rows[ROW_COUNT], m = page_rows(all), n = 0, at = 0, sec = sysmenu_section_of(cursor);
    for (int i = 0; i < m; i++) if (sysmenu_section_of(all[i]) == sec) rows[n++] = all[i];
    if (!n) return;
    for (int r = 0; r < n; r++) if (rows[r] == cursor) at = r;
    cursor = rows[(at + dir + n) % n];
}

/* A dump runs (graphics or audio: one at a time), and its progress. */
static int dumping(void) { return gfxdump_running() || sounddump_running(); }

static void dump_progress(int *done, int *total, float *share) {
    if (gfxdump_running()) gfxdump_progress(done, total, share);
    else sounddump_progress(done, total, share);
}

static void controls_input(uint32_t act) {
    if (act & (KEY_B | KEY_SELECT)) controls_page = 0;
    if (act & KEY_UP) ctl_cursor = (ctl_cursor + ROW_RESET) % (ROW_RESET + 1);
    if (act & KEY_DOWN) ctl_cursor = (ctl_cursor + 1) % (ROW_RESET + 1);
    if (ctl_cursor == ROW_ICONS) {
        if (act & (KEY_LEFT | KEY_RIGHT)) controls_set_icons(controls_icons() + (act & KEY_LEFT ? -1 : 1));
        return;
    }
    if (act & (KEY_LEFT | KEY_RIGHT)) ctl_pad = !ctl_pad;
    if (act & KEY_A) {
        if (ctl_cursor == ROW_RESET) {
            controls_reset();
            display_message(ui_text("Controls: defaults restored"), 2000);
        } else {
            controls_capture_start(ctl_cursor, ctl_pad);
        }
    }
}

/* The Achievements page's rows: the RetroAchievements heading, name, password and Log in, then Egg of Time's own achievements' heading and
 * Reset; or, logged in, the heading, the name and Log out. */
enum { CH_NAME = 1, CH_PASSWORD, CH_LOGIN, CH_LOGOUT, CH_LOCAL, CH_RESET, CH_RA };
#define CH_ROWS 6
static int reset_asked; /* A on Reset asked to confirm: Yes resets, No does not */
/* The virtual pad's Quick load (sysmenu_ask_load): the menu opened on "Load the quick save?" alone; A (Yes) loads,
 * B (No) keeps playing, both close it. */
static int load_asked;
static volatile int load_ask_pending;
static int ch_rows(int *rows) {
    int n = 0;
    rows[n++] = CH_RA;
    rows[n++] = CH_NAME;
    if (cheevos_state() == CHEEVOS_LOGGED_IN) {
        rows[n++] = CH_LOGOUT;
    } else {
        rows[n++] = CH_PASSWORD;
        rows[n++] = CH_LOGIN;
        rows[n++] = CH_LOCAL;
        rows[n++] = CH_RESET;
    }
    return n;
}

/* The page's rows: ch_rows', then, from row *fixed on, the game's achievements: RetroAchievements' (*items) when
 * logged in, else Egg of Time's own (*local). */
static int ch_total(int *rows, int *fixed, const CheevosItem **items, const LaItem **local) {
    *fixed = ch_rows(rows);
    *items = NULL, *local = NULL;
    if (ch_password[0] && cheevos_state() == CHEEVOS_LOGGED_IN) SDL_memset(ch_password, 0, sizeof ch_password);
    return *fixed + (cheevos_state() == CHEEVOS_LOGGED_IN ? cheevos_list(items) : la_list(local));
}

static void typing_end(void) {
    if (!typing) return;
    if (typing == CH_NAME) ch_cursor = 2; /* on to the password */
    typing = 0;
    display_text_input(0);
    released_wait = 1;
}

int sysmenu_text_event(const SDL_Event *e) {
    if (!typing) return 0;
    char *text = typing == CH_NAME ? ch_name : ch_password;
    size_t size = typing == CH_NAME ? sizeof ch_name : sizeof ch_password, len = SDL_strlen(text);
    switch (e->type) {
    case SDL_EVENT_TEXT_INPUT:
        if (len + SDL_strlen(e->text.text) < size) SDL_strlcat(text, e->text.text, size);
        return 1;
    case SDL_EVENT_KEY_DOWN:
        if (e->key.scancode == SDL_SCANCODE_BACKSPACE) {
            while (len && (text[--len] & 0xC0) == 0x80) {} /* a whole UTF-8 character */
            text[len] = 0;
        } else if (e->key.scancode == SDL_SCANCODE_RETURN || e->key.scancode == SDL_SCANCODE_KP_ENTER ||
                   e->key.scancode == SDL_SCANCODE_ESCAPE || e->key.scancode == SDL_SCANCODE_TAB) {
            typing_end();
        }
        return 1;
    case SDL_EVENT_KEY_UP: return 1;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: typing_end(); return 1;
    default: return 0;
    }
}

/* A Yes/No question's keys: a direction moves between Yes and No, A answers the one chosen, B answers No. Returns
 * -1 while it is still asked, else 1 for Yes. */
static int answer(uint32_t act) {
    if (act & (KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN)) yes = !yes;
    if (!(act & (KEY_A | KEY_B))) return -1;
    return (act & KEY_A) && yes;
}

static void cheevos_input(uint32_t act) {
    int rows[CH_ROWS], fixed;
    const CheevosItem *items;
    const LaItem *local;
    int n = ch_total(rows, &fixed, &items, &local);
    ch_cursor = SDL_min(ch_cursor, n - 1); /* the rows change with logging in and out */
    if (reset_asked) { /* the answer to "Reset?" */
        int a = answer(act);
        if (a < 0) return;
        reset_asked = 0;
        if (a && ch_cursor < fixed && rows[ch_cursor] == CH_RESET) {
            la_reset();
            display_message(ui_text("Egg of Time achievements reset"), 2500);
        }
        return;
    }
    if (act & (KEY_B | KEY_SELECT)) cheevos_page = 0;
    if (act & KEY_UP) ch_cursor = (ch_cursor + n - 1) % n;
    if (act & KEY_DOWN) ch_cursor = (ch_cursor + 1) % n;
    if (act & KEY_LEFT) ch_cursor = SDL_max(ch_cursor - CH_PAGE, 0); /* a page up or down the list */
    if (act & KEY_RIGHT) ch_cursor = SDL_min(ch_cursor + CH_PAGE, n - 1);
    if (!(act & KEY_A) || ch_cursor >= fixed || cheevos_state() == CHEEVOS_LOGGING_IN) return;
    switch (rows[ch_cursor]) {
    case CH_NAME:
        if (cheevos_state() == CHEEVOS_LOGGED_OUT) typing = CH_NAME, display_text_input(1);
        break;
    case CH_PASSWORD: typing = CH_PASSWORD, display_text_input(1); break;
    case CH_LOGIN:
        if (!ch_name[0] || !ch_password[0]) {
            display_message(ui_text("RetroAchievements: type your name and password"), 2500);
            break;
        }
        cheevos_login(ch_name, ch_password); /* the password stays typed until the login succeeds (ch_total) */
        break;
    case CH_LOGOUT:
        cheevos_logout();
        ch_cursor = 1; /* the name */
        break;
    case CH_RESET: reset_asked = 1, yes = 0; break;
    }
}

static void apply(uint32_t act, uint32_t keys, int left, Uint64 now);

static void start(void) { /* at the settings' first row */
    cursor = top = confirm = controls_page = cheevos_page = cheats_page = steam_page = audio_page = quit_asked = reset_asked = load_asked = 0;
    int rows[ROW_COUNT];
    page_rows(rows), cursor = rows[0];
}

void sysmenu_open(void) {
    if (place != SS_MENU_NONE) return;
    place = PLACE_ANY, yes = 0;
    start();
    SDL_SetAtomicInt(&open_now, 1);
}

void sysmenu_close(void) {
    if (place == SS_MENU_NONE) return;
    if (typing) typing_end();
    if (controls_capturing()) controls_capture_cancel();
    confirm = CONFIRM_NONE, released_wait = quit_asked = reset_asked = load_asked = 0;
    place = SS_MENU_NONE;
    SDL_SetAtomicInt(&open_now, 0);
}

static uint32_t input(uint32_t keys) {
    uint32_t pressed = keys & ~prev_keys;
    Uint64 now = SDL_GetTicks();
    prev_keys = keys;
    int f1 = f1_pressed, ask = load_ask_pending;
    f1_pressed = load_ask_pending = 0;
    if (place == SS_MENU_NONE) {
        if ((f1 || ask) && (mm_is_open() || (place = ss_menu_place()) == SS_MENU_NONE)) place = PLACE_ANY;
        if (f1 || ask || ((pressed & KEY_SELECT) && (place = ss_menu_place()) != SS_MENU_NONE)) {
            start();
            load_asked = ask && !f1, yes = 0;
            blocked = keys;
            return 0;
        }
        blocked &= keys;
        return (keys & ~blocked) | (now < resume_until ? KEY_START : 0);
    }
    if ((pressed & KEY_SELECT) && !typing && !controls_capturing()) f1 = 1; /* SELECT: back to the game from any page */
    uint32_t dirs = keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT), act = pressed;
    repeating = 0;
    if (pressed & dirs) {
        repeat_at = now + REPEAT_DELAY_MS;
    } else if (dirs && now >= repeat_at) {
        act |= dirs;
        repeating = 1;
        repeat_at = now + REPEAT_MS;
    }
    int left = place != PLACE_ANY && ss_menu_place() != place; /* the game moved on */
    if (f1) { /* closes it wherever it is, as from its first page */
        if (typing) typing_end();
        if (controls_capturing()) controls_capture_cancel();
        confirm = CONFIRM_NONE, released_wait = quit_asked = reset_asked = load_asked = 0;
        act = KEY_B, controls_page = cheevos_page = cheats_page = steam_page = audio_page = 0;
    }
    apply(act, keys, left, now);
    return 0;
}

/* A setting's value set (Left/Right, or a choice picked on the touch screen); a language other than the game's
 * asks whether to restart now. */
static void set_value(int i, int v) {
    display_setting_set(i, v);
    rt_menu_cursor_sound(); /* as the cursor moving: the option's value moves along */
    if ((i == SET_LANGUAGE || i == SET_LANGUAGE_JP) && display_language() != rt_language()) { /* a Steam language is
                                                                                                 * served at once (st_frame) */
        confirm = CONFIRM_LANGUAGE;
        yes = 0;
    }
}

/* The keys act pressed (keys: those held) on the page shown, the menu open; left: the game moved on (it closes). */
static void apply(uint32_t act, uint32_t keys, int left, Uint64 now) {
    if (typing) {
        if (!left) return;
        typing_end();
    }
    if (controls_capturing()) {
        if (!left) {
            released_wait = 1;
            return;
        }
        controls_capture_cancel();
    }
    if (released_wait) {
        if (keys && !left) return;
        released_wait = 0;
        act = 0;
    }
    if (confirm && !left) {
        if (answer(act) >= 0) {
            int asked = confirm;
            confirm = CONFIRM_NONE;
            if (asked == CONFIRM_DUMP) {
                if ((act & KEY_A) && yes) gfxdump_start(), dump_since = now;
            } else if (asked == CONFIRM_DUMP_AUDIO) {
                if ((act & KEY_A) && yes) sounddump_start(), dump_since = now;
            } else if ((act & KEY_A) && yes) {
                rt_state_request = RT_STATE_REBOOT;
                place = SS_MENU_NONE;
                blocked = keys;
            } else {
                display_message(ui_text("Language: applies at the next start"), 2500);
            }
        }
        return;
    }
    if (controls_page && !left) {
        controls_input(act);
        return;
    }
    if (cheevos_page && !left) {
        cheevos_input(act);
        return;
    }
    if ((cheats_page || steam_page || audio_page) && (act & (KEY_B | KEY_SELECT)) && !left) {
        cheats_page = steam_page = audio_page = 0, cursor = settings_cursor, top = settings_top;
        return;
    }
    if (load_asked) { /* the answer to "Load the quick save?": Yes loads, No keeps playing; both close the menu */
        int a = left ? 0 : answer(act);
        if (a < 0) return;
        if (a) rt_state_load_path[0] = 0, rt_state_request = RT_STATE_LOAD;
        load_asked = 0, place = SS_MENU_NONE, blocked = keys;
        return;
    }
    if (quit_asked && !left) { /* the answer to "Quit to title?", "Exit the game?": Yes quits, No keeps playing */
        int a = answer(act);
        if (a < 0) return;
        quit_asked = 0;
        if (a && cursor == ROW_QUIT) {
            resume_quit_to_title();
            place = SS_MENU_NONE;
            blocked = keys;
        } else if (a && cursor == ROW_EXIT) {
            place = SS_MENU_NONE;
            blocked = keys;
            SDL_Event quit = {.type = SDL_EVENT_QUIT}; /* as the window closed: main.c writes the resume point */
            SDL_PushEvent(&quit);
        }
        return;
    }
    if ((act & (KEY_B | KEY_SELECT)) || left) {
        if (place == SS_MENU_PAUSE && !left) resume_until = now + RESUME_MS;
        place = SS_MENU_NONE;
        blocked = keys;
        return;
    }
    if (dumping()) return; /* the progress covers the rows */
    if (act & KEY_UP) cursor_step(-1);
    if (act & KEY_DOWN) cursor_step(1);
    if (cursor == ROW_STEAM) {
        if (act & KEY_A) settings_cursor = cursor, settings_top = top, steam_page = 1, cursor = ROW_STEAM_PATH, top = 0;
    } else if (cursor == ROW_AUDIO) {
        if (act & KEY_A) settings_cursor = cursor, settings_top = top, audio_page = 1, cursor = SET_AUDIOS, top = 0;
    } else if (cursor == ROW_STEAM_PATH) {
        if ((act & KEY_A) && !se_available()) display_steam_pick();
    } else if (cursor == ROW_CONTROLS) {
        if (act & KEY_A) controls_page = 1, ctl_cursor = ctl_pad = ctl_top = 0;
    } else if (cursor == ROW_PAD_EDIT) {
        if (act & KEY_A) vpad_edit_start(); /* the menu stays open under it, and is back after it */
    } else if (cursor == ROW_CHEATS) {
        if (act & KEY_A) settings_cursor = cursor, settings_top = top, cheats_page = 1, cursor = SET_CHEATS, top = 0;
    } else if (cursor == ROW_CHEEVOS) {
        if (act & KEY_A) cheevos_page = 1, ch_cursor = 1, ch_top = reset_asked = 0; /* on the name, below the heading */
    } else if (cursor == ROW_DUMP) {
        if (act & KEY_A) confirm = CONFIRM_DUMP, yes = 0;
    } else if (cursor == ROW_DUMP_AUDIO) {
        if (act & KEY_A) confirm = CONFIRM_DUMP_AUDIO, yes = 0;
    } else if (cursor == ROW_QUIT || cursor == ROW_EXIT) {
        if (act & KEY_A) quit_asked = 1, yes = 0;
    } else if (is_volume(cursor) && (act & (KEY_LEFT | KEY_RIGHT))) {
        int v = display_setting_get(cursor), step = repeating ? 2 : 1; /* 10% a repeat, 5% a press */
        int to = SDL_clamp(v + (act & KEY_RIGHT ? step : -step), 0, display_setting_count(cursor) - 1);
        if (to != v) set_value(cursor, to);
    } else if ((act & KEY_A) && cursor < SET_COUNT && display_setting_count(cursor) == 2) {
        set_value(cursor, !display_setting_get(cursor)); /* a toggle: A flips it too */
    } else if (act & (KEY_LEFT | KEY_RIGHT)) {
        int n = display_setting_count(cursor);
        set_value(cursor, (display_setting_get(cursor) + ((act & KEY_RIGHT) ? 1 : n - 1)) % n);
    }
}

/* Where the cursor is, on whichever page: when it moves, the game's cursor sound plays (rt_menu_cursor_sound), as it
 * does when Left/Right change a setting's value. */
static int cursor_at(void) {
    int page = controls_page ? 1 : cheevos_page ? 2 : cheats_page ? 3 : steam_page ? 4 : audio_page ? 5 : 0;
    int at = controls_page ? ctl_cursor * 2 + ctl_pad : cheevos_page ? ch_cursor : cursor;
    return place == SS_MENU_NONE ? -1 : confirm ? 0x40000 | yes : page << 16 | at;
}

uint32_t sysmenu_input(uint32_t keys) {
    int images, files;
    if (gfxdump_finished(&images)) {
        char text[96];
        SDL_snprintf(text, sizeof text, ui_text("Graphics: %d images in mods/graphics/dump"), images);
        display_message(text, 4000);
    }
    if (sounddump_finished(&files)) {
        char text[96];
        SDL_snprintf(text, sizeof text, ui_text("Audio: %d files in mods/sounds/dump"), files);
        display_message(text, 4000);
    }
    int ok;
    if (display_steam_picked(&ok)) {
        display_message(ui_text(ok ? "Steam version connected" : "No Steam resources.bin there"), 3000);
        if (ok) rt_menu_cursor_sound();
    }
    int was = cursor_at();
    uint32_t game_keys = input(keys);
    int now = cursor_at();
    if (was >= 0 && now >= 0 && was != now && (was >> 16) == (now >> 16)) rt_menu_cursor_sound(); /* not a page changing */
    SDL_SetAtomicInt(&open_now, place != SS_MENU_NONE);
    return game_keys;
}

int sysmenu_is_open(void) { return SDL_GetAtomicInt(&open_now); }
void sysmenu_f1(void) { f1_pressed = 1; }
void sysmenu_ask_load(void) { load_ask_pending = 1; }
int sysmenu_asking_load(void) { return SDL_GetAtomicInt(&open_now) && load_asked; }

/* ---- drawing ---- */

/* text cut to at most w pixels wide, ending in ".." when cut (a buffer shared by every call). */
static const char *fit(const char *text, int w) {
    static char buf[256];
    if (ui_text_width(text) <= w) return text;
    for (size_t n = SDL_min(SDL_strlen(text), sizeof buf - 3);; n--) {
        if ((text[n] & 0xC0) == 0x80) continue; /* a whole UTF-8 character */
        SDL_memcpy(buf, text, n);
        SDL_memcpy(buf + n, "..", 3);
        if (n == 0 || ui_text_width(buf) <= w) break;
    }
    return buf;
}

/* A row's line in the footer: Exit game's by whether a resume point is kept. */
static const char *row_description(int i) {
    if (i == ROW_EXIT && !display_setting_get(SET_RESUME)) return ui_text("Closes the game. Unsaved progress is lost.");
    return ui_text(descriptions[i]);
}

/* A running dump's progress for the footer: the files done and the time left at the pace so far. */
static const char *dump_status(void) {
    static char buf[160];
    int done, total;
    float share;
    dump_progress(&done, &total, &share);
    if (!total) return ui_text("Listing the game's files...");
    char left[80];
    Uint64 spent = SDL_GetTicks() - dump_since, rest = share > 0 ? (Uint64)((double)spent * (1 - share) / share) : 0;
    if (share < 0.02f || spent < 2000) SDL_strlcpy(left, ui_text("Working out the time left..."), sizeof left);
    else if (rest < 60000) SDL_snprintf(left, sizeof left, ui_text("About %d s left"), (int)(rest / 1000) + 1);
    else SDL_snprintf(left, sizeof left, ui_text("About %d min left"), (int)((rest + 30000) / 60000));
    SDL_snprintf(buf, sizeof buf, ui_text("%d of %d files"), done, total);
    SDL_snprintf(buf + SDL_strlen(buf), sizeof buf - SDL_strlen(buf), ". %s. %s", left, ui_text("Closing the menu leaves it running."));
    return buf;
}

/* A Controls binding's line in the footer: what to press, or the binding being captured. */
static const char *binding_description(int c) {
    if (controls_capturing() && controls_capture_conflict()) {
        static char used[96];
        SDL_snprintf(used, sizeof used, ui_text("%s uses that one. Press another."), ui_text(controls_capture_conflict()));
        return used;
    }
    if (controls_capturing()) return ui_text(ctl_pad ? "Press a gamepad button. Esc: cancel." : "Press a key. Esc: cancel.");
    return ui_text(c == CTL_EXIT_GAME ? "Hold for 3 seconds to exit the game." : "{A} change.  Left/Right: key or pad.");
}

/* A row's label and value: a display setting's, or an action's (Controls, Cheats, Achievements, the dumps). */
static const char *row_title(int i) {
    if (i == ROW_STEAM) return ui_text("Connect Steam version");
    if (i == ROW_STEAM_PATH) return ui_text("Steam version path");
    if (i == ROW_AUDIO) return ui_text("Audio settings");
    if (i == ROW_CONTROLS) return ui_text("Controls");
    if (i == ROW_PAD_EDIT) return ui_text("Customize");
    if (i == ROW_CHEATS) return ui_text("Cheats");
    if (i == ROW_CHEEVOS) return ui_text("Achievements");
    if (i == ROW_DUMP_AUDIO) return ui_text("Dump audio");
    if (i == ROW_QUIT) return ui_text("Quit to title");
    if (i == ROW_EXIT) return ui_text("Exit game");
    return ui_text(i == ROW_DUMP ? "Dump graphics" : display_setting_title(i));
}

static const char *row_value(int i, int w) {
    static char buf[16];
    int done, total;
    float share;
    if (i == ROW_STEAM || i == ROW_AUDIO) return ui_text("{A} Go to Config");
    if (i == ROW_STEAM_PATH) return fit(ui_text(se_available() ? "Connected!" : "{A} Search folder"), w);
    if (i == ROW_CONTROLS || i == ROW_PAD_EDIT) return ui_text("{A} change");
    if (i == ROW_CHEATS) { /* On while any cheat is */
        int on = 0;
        for (int c = SET_CHEATS; c < SET_COUNT; c++) on |= display_setting_get(c);
        return ui_text(on ? "On" : "Off");
    }
    if (i == ROW_QUIT || i == ROW_EXIT) return fit(ui_text(quit_asked && cursor == i ? "Sure?" : i == ROW_EXIT ? "{A} exit" : "{A} quit"), w);
    if (i == ROW_CHEEVOS) {
        int st = cheevos_state();
        return st == CHEEVOS_LOGGED_IN ? fit(cheevos_user(), w) : ui_text(st == CHEEVOS_LOGGING_IN ? "Logging in..." : "{A} log in");
    }
    if (i != ROW_DUMP && i != ROW_DUMP_AUDIO) return fit(ui_text(display_setting_label(i, display_setting_get(i))), w);
    if (!(i == ROW_DUMP ? gfxdump_running() : sounddump_running())) return ui_text("{A} dump");
    dump_progress(&done, &total, &share);
    SDL_snprintf(buf, sizeof buf, "%d%%", (int)(share * 100));
    return buf;
}

/* The open question's three lines (confirm: the language's restart, a dump). */
static void confirm_lines(const char **out) {
    static const char *const language[] = {"Restart the game now?", "The new language needs a restart.", "Unsaved progress will be lost."};
    static const char *const dump[] = {"Dump all game graphics?", "Every sprite and background, to", "mods/graphics/dump. May take a while."};
    static const char *const audio[] = {"Dump all game audio?", "Every sound effect and sample, to", "mods/sounds/dump. May take a while."};
    const char *const *l = confirm == CONFIRM_DUMP ? dump : confirm == CONFIRM_DUMP_AUDIO ? audio : language;
    for (int i = 0; i < 3; i++) out[i] = ui_text(l[i]);
}

/* A text field's value: the text (the password as stars), with a cursor while typed in, else a hint. */
static const char *field_value(int row, int w) {
    static char buf[80];
    const char *text = row == CH_NAME ? ch_name : ch_password;
    if (row == CH_NAME && cheevos_state() == CHEEVOS_LOGGED_IN) return fit(cheevos_user(), w);
    if (!text[0] && typing != row) return ui_text("{A} type");
    size_t n = 0;
    if (row == CH_PASSWORD) {
        for (const char *p = text; *p && n < 40; p++) {
            if ((*p & 0xC0) != 0x80) buf[n++] = '*';
        }
        buf[n] = 0;
    } else {
        SDL_strlcpy(buf, text, sizeof buf - 1);
        n = SDL_strlen(buf);
    }
    if (typing != row) return fit(buf, w);
    buf[n] = '_', buf[n + 1] = 0;
    const char *v = buf; /* while typing, the end of the text stays in view */
    while (*v && ui_text_width(v) > w) v++;
    return v;
}

/* An achievement of the page's lists. */
typedef struct Achievement {
    const char *title, *description, *progress;
    unsigned points;
    int unlocked;
    const uint32_t *badge; /* CHEEVOS_BADGE square, or NULL: a dark square */
    int grey;              /* greyed here (Egg of Time's own, locked); RetroAchievements' come greyed */
} Achievement;

/* Entry i of the page's achievements, either set's. */
static Achievement ch_item(const CheevosItem *items, const LaItem *local, int i) {
    if (local) return (Achievement){local[i].title, local[i].description, "", local[i].points, local[i].unlocked, local[i].badge, !local[i].unlocked};
    return (Achievement){items[i].title, items[i].description, items[i].progress, items[i].points, items[i].unlocked, cheevos_badge(items[i].image_url), 0};
}

static const char *cheevos_footer(void) {
    int rows[CH_ROWS], fixed;
    const CheevosItem *items;
    const LaItem *local;
    int n = ch_total(rows, &fixed, &items, &local);
    if (ch_cursor >= n) return ""; /* the list changed under the cursor (a login just finished): clamped next frame */
    if (typing) return ui_text("Type, then Enter.");
    if (cheevos_state() == CHEEVOS_LOGGING_IN) return ui_text("Logging in...");
    if (ch_cursor >= fixed) {
        Achievement a = ch_item(items, local, ch_cursor - fixed);
        static char buf[96];
        if (a.unlocked) return ui_text("Unlocked.");
        if (!a.progress[0]) return ui_text("Not unlocked yet.");
        SDL_snprintf(buf, sizeof buf, ui_text("Not unlocked yet: %s so far."), a.progress);
        return buf;
    }
    switch (rows[ch_cursor]) {
    case CH_RA: return ui_text("Achievements of retroachievements.org.");
    case CH_LOCAL: return ui_text("Kept on this computer, while logged out.");
    case CH_RESET: return ui_text(reset_asked ? "{A} forget them all. {B} keep them." : "Forget every Egg of Time achievement.");
    case CH_NAME:
        return ui_text(cheevos_state() == CHEEVOS_LOGGED_IN ? "Achievements unlock as you play." : "Your retroachievements.org name.");
    case CH_PASSWORD: return ui_text("Only a login token is saved.");
    case CH_LOGIN: return ui_text("No keyboard? See retroachievements.ini");
    default: return ui_text("{A} log out.");
    }
}

void sysmenu_draw_select_button(uint32_t *s, int x1, int y1) {
    UiRect r = {x1 - SELECT_BUTTON_W, y1 - SELECT_BUTTON_H, SELECT_BUTTON_W, SELECT_BUTTON_H};
    ui_panel(s, r, &UI_BUTTON);
    ui_draw_text(s, "SELECT", r.x + (r.w - ui_text_width("SELECT")) / 2, r.y + 3, UI_WHITE);
}

/* ---- the rows, for a second screen (touch_menu.c): the same pages, values and actions as the keys' ---- */

int sysmenu_page(void) {
    return controls_page ? SM_PAGE_CONTROLS : cheevos_page ? SM_PAGE_ACHIEVEMENTS : cheats_page ? SM_PAGE_CHEATS
           : steam_page  ? SM_PAGE_STEAM
           : audio_page  ? SM_PAGE_AUDIO
                         : SM_PAGE_SETTINGS;
}

/* Keys pressed once on the page shown, as from a pad, with the cursor sound when the cursor moves. */
static void press(uint32_t keys) {
    if (place == SS_MENU_NONE) return;
    int was = cursor_at();
    repeating = 0;
    released_wait = 0; /* it waits for a key bound just now to be let go: not for a finger */
    apply(keys, 0, 0, SDL_GetTicks());
    int now = cursor_at();
    if (now >= 0 && was != now && (was >> 16) == (now >> 16)) rt_menu_cursor_sound();
    SDL_SetAtomicInt(&open_now, place != SS_MENU_NONE);
}

void sysmenu_go(int page) {
    if (place == SS_MENU_NONE || page == sysmenu_page()) return;
    if (typing) typing_end();
    if (controls_capturing()) controls_capture_cancel();
    confirm = CONFIRM_NONE, quit_asked = reset_asked = 0;
    if (sysmenu_page() != SM_PAGE_SETTINGS) press(KEY_B); /* back to the settings */
    static const int row_of[] = {[SM_PAGE_STEAM] = ROW_STEAM, [SM_PAGE_AUDIO] = ROW_AUDIO, [SM_PAGE_CHEATS] = ROW_CHEATS, [SM_PAGE_CONTROLS] = ROW_CONTROLS,
                                 [SM_PAGE_ACHIEVEMENTS] = ROW_CHEEVOS};
    if (page != SM_PAGE_SETTINGS) cursor = row_of[page], press(KEY_A);
}

int sysmenu_rows(int *rows, int max) {
    int all[ROW_COUNT + 256], n = 0;
    if (controls_page) {
        for (int r = 0; r <= ROW_RESET; r++) all[n++] = r;
    } else if (cheevos_page) {
        int ch[CH_ROWS], fixed;
        const CheevosItem *items;
        const LaItem *local;
        int total = ch_total(ch, &fixed, &items, &local);
        for (int r = 0; r < total && n < (int)SDL_arraysize(all); r++) all[n++] = r;
    } else {
        n = page_rows(all);
    }
    n = SDL_min(n, max);
    SDL_memcpy(rows, all, (size_t)n * sizeof *rows);
    return n;
}

SmRow sysmenu_row(int row, int value_w) {
    SmRow r = {SM_ROW_ACTION, "", "", "", 0, 0, 0, "", NULL, 0, 0};
    if (controls_page) {
        int c = row & 0xFF;
        if (c > ROW_RESET) return r; /* not a row of this page */
        r.lit = c == ctl_cursor;
        if (c == ROW_RESET) {
            r.title = ui_text("Reset to defaults");
            r.description = ui_text("{A} restore the default controls.");
            return r;
        }
        if (c == ROW_ICONS) {
            r.kind = SM_ROW_CHOICE, r.title = ui_text("Button icons");
            r.value = ui_text(controls_icons_name(controls_icons()));
            r.description = ui_text("The buttons' icons. Auto: the pad's.");
            r.count = CTL_ICONS_COUNT, r.current = controls_icons();
            return r;
        }
        int capturing = controls_capturing() && r.lit;
        r.kind = SM_ROW_BINDING, r.title = ui_text(controls_name(c));
        if (r.lit) r.description = binding_description(c);
        r.value = capturing && !ctl_pad ? ui_text("Press...") : controls_key_label(c);
        r.value2 = capturing && ctl_pad ? ui_text("Press...") : ui_text(controls_pad_label(c));
        r.current = ctl_pad;
        return r;
    }
    if (cheevos_page) {
        int ch[CH_ROWS], fixed;
        const CheevosItem *items;
        const LaItem *local;
        int n = ch_total(ch, &fixed, &items, &local);
        r.lit = row == ch_cursor;
        if (r.lit) r.description = cheevos_footer();
        if (row < 0 || row >= n) return r;
        if (row >= fixed) {
            Achievement a = ch_item(items, local, row - fixed);
            static char right[32];
            if (a.progress[0]) SDL_snprintf(right, sizeof right, "%s", a.progress);
            else SDL_snprintf(right, sizeof right, "%u %s", a.points, a.points == 1 ? "pt" : "pts");
            r.kind = SM_ROW_ACHIEVEMENT, r.title = a.title, r.value = right, r.value2 = a.description;
            r.badge = a.badge, r.unlocked = a.unlocked, r.grey = a.grey;
            return r;
        }
        switch (ch[row]) {
        case CH_RA: r.kind = SM_ROW_HEADING, r.title = "RetroAchievements"; break;
        case CH_LOCAL: {
            static char head[96];
            SDL_snprintf(head, sizeof head, ui_text("Egg of Time achievements: %d of %d"), la_unlocked_count(), LA_COUNT);
            r.kind = SM_ROW_HEADING, r.title = head;
            break;
        }
        case CH_NAME:
        case CH_PASSWORD:
            r.kind = SM_ROW_FIELD;
            r.title = ui_text(ch[row] == CH_PASSWORD ? "Password" : cheevos_state() == CHEEVOS_LOGGED_IN ? "Player" : "Name");
            r.value = field_value(ch[row], value_w);
            r.current = typing == ch[row];
            break;
        default:
            r.title = ui_text(ch[row] == CH_RESET ? "Reset Egg of Time achievements"
                              : ch[row] == CH_LOGOUT ? "Log out"
                              : cheevos_state() == CHEEVOS_LOGGING_IN ? "Logging in..."
                                                                      : "Log in");
        }
        return r;
    }
    r.lit = row == cursor;
    r.title = row_title(row);
    r.value = row_value(row, value_w);
    r.description = row_description(row);
    if (row == SET_SHADER && display_shader_path()) r.description = display_shader_path();
    if ((row == ROW_DUMP && gfxdump_running()) || (row == ROW_DUMP_AUDIO && sounddump_running())) r.description = dump_status();
    if (row < SET_COUNT) {
        r.count = display_setting_count(row), r.current = display_setting_get(row);
        char off[32];
        SDL_strlcpy(off, display_setting_label(row, 0), sizeof off); /* the label's buffer is shared */
        int two = r.count == 2 && (!SDL_strcmp(off, "Off") || !SDL_strcmp(off, "No"));
        r.kind = is_volume(row) ? SM_ROW_SLIDER : two ? SM_ROW_SWITCH : SM_ROW_CHOICE;
    }
    return r;
}

const char *sysmenu_choice_label(int row, int value) {
    if (controls_page && row == ROW_ICONS) return ui_text(controls_icons_name(value));
    return ui_text(display_setting_label(row, value));
}

void sysmenu_press(int row, uint32_t keys) {
    if (place == SS_MENU_NONE) return;
    if (controls_page) ctl_cursor = row & 0xFF, ctl_pad = (row >> 8) & 1;
    else if (cheevos_page) ch_cursor = row;
    else cursor = row;
    press(keys);
}

void sysmenu_pick(int row, int value) {
    if (place != SS_MENU_NONE && controls_page && row == ROW_ICONS) {
        ctl_cursor = ROW_ICONS;
        controls_set_icons(value);
        return;
    }
    if (place == SS_MENU_NONE || controls_page || cheevos_page || row < 0 || row >= SET_COUNT) return;
    cursor = row;
    set_value(row, value);
}

int sysmenu_question(const char **lines, int max, int *yes_chosen) {
    if (place == SS_MENU_NONE || max < 3) return 0;
    *yes_chosen = yes;
    if (confirm) {
        confirm_lines(lines);
        return 3;
    }
    if (load_asked) {
        lines[0] = ui_text("Load the quick save?"), lines[1] = ui_text("Play since it was saved is lost.");
        return 2;
    }
    if (quit_asked && cursor == ROW_EXIT) {
        lines[0] = ui_text("Exit the game?");
        lines[1] = ui_text(display_setting_get(SET_RESUME) ? "Saves the resume point." : "Unsaved progress will be lost.");
        return 2;
    }
    if (quit_asked) {
        lines[0] = ui_text("Quit to title?"), lines[1] = ui_text("Deletes the resume point.");
        return 2;
    }
    if (reset_asked && cheevos_page) {
        lines[0] = ui_text("Reset all Egg of Time achievements?");
        return 1;
    }
    return 0;
}

void sysmenu_answer(int yes_chosen) {
    if (confirm || quit_asked || reset_asked || load_asked) yes = yes_chosen, press(KEY_A);
}

/* The touch screen's sections: the settings page's rows by what they change; the other pages, each its own. */
int sysmenu_section_of(int row) {
    switch (sysmenu_page()) {
    case SM_PAGE_STEAM: return SM_SEC_STEAM;
    case SM_PAGE_AUDIO: return SM_SEC_SOUND;
    case SM_PAGE_CHEATS: return SM_SEC_CHEATS;
    case SM_PAGE_CONTROLS: return SM_SEC_CONTROLS;
    case SM_PAGE_ACHIEVEMENTS: return SM_SEC_ACHIEVEMENTS;
    }
    switch (row) {
    case SET_WINDOW: case SET_LAYOUT: case SET_SECOND: case SET_ASPECT: case SET_ZOOM: case SET_ZOOM_UI: case SET_FILL:
    case SET_MINIMAP: case SET_MINIMAP_SIZE: case SET_MINIMAP_BG: return SM_SEC_SCREENS;
    case SET_RESOLUTION: case SET_FRAMERATE: case SET_VSYNC: case SET_FRAMESKIP: case SET_FILTER: case SET_SHADER:
    case SET_COLOR: case SET_FONT_BIG: case SET_FONT_SMALL: return SM_SEC_PICTURE;
    case SET_VOL_MASTER: case SET_VOL_MUSIC: case SET_VOL_EFFECTS: case ROW_AUDIO:
    case SET_MODS: case SET_FF_MUSIC: case SET_FF_SOUND: return SM_SEC_SOUND;
    case SET_PAD_LAYOUT: case ROW_PAD_EDIT:
    case SET_PAD_SIZE: case SET_PAD_OPACITY: case SET_PAD_SAVE: case SET_PAD_LOAD: case SET_PAD_MENU: case SET_PAD_FF: return SM_SEC_PAD;
    case ROW_STEAM: return SM_SEC_STEAM;
    case ROW_CHEATS: return SM_SEC_CHEATS;
    case ROW_CONTROLS: return SM_SEC_CONTROLS;
    case ROW_CHEEVOS: return SM_SEC_ACHIEVEMENTS;
    case ROW_DUMP: case ROW_DUMP_AUDIO: return SM_SEC_TOOLS;
    default: return SM_SEC_GAME; /* Language, the intro's skips, Quit to title, Exit game, and any setting not placed */
    }
}

const char *sysmenu_section_title(int sec) {
    static const char *const titles[SM_SEC_COUNT] = {"General", "Screens", "Picture", "Sound", "Touch pad", "Steam version",
                                                     "Cheats", "Controls", "Achievements", "Tools"};
    return sec >= 0 && sec < SM_SEC_COUNT ? ui_text(titles[sec]) : "";
}

int sysmenu_typing(void) { return typing != 0; }
void sysmenu_stop_typing(void) { typing_end(); }
