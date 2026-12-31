/* Presentation of the two 256x192 screens: window, layout, internal resolution, filter, aspect ratio, touch
 * mapping, and the display settings (System Settings menu, eggoftime.ini next to the executable).
 *
 * Layouts: top screen only (the default in single screen mode), stacked (the default otherwise), side by
 * side; "swap" exchanges the screens (with top-only it shows the bottom screen alone). Top-only shows the main
 * screen of single screen mode (single_screen.c), which lays the boot and title screens out on one screen;
 * the other layouts show both DS screens as they are.
 *
 * Aspect ratio is widescreen, not stretching: 5:3, 16:9, 21:9 or the window's own shape ("Fit screen") ask the
 * renderer (video_set_wide_margin) to draw the top screen wider, showing more of the world where single
 * screen mode allows it (the field), also in the main window beside the second screen window; the main screen
 * then arrives wider than 256 columns. Other scenes, and Original, stay 4:3.
 *
 * Pixel shape: square as on the DS, or 8:7 as the SNES showed the same sprites on a TV. The stretch is the last fit
 * into the window alone (pixel_width); the wide views show fewer columns for it, in the same shape.
 *
 * Each window frame draws the shown screens into an internal target of N times the layout's native size
 * (Auto: the next integer multiple of the size on screen, up to 11x = 2112 rows, the largest within 4K),
 * then fits that target into the window. Filters: Pixel (nearest throughout, integer scaling), Sharp (nearest
 * to the internal size, then a smooth fit: the default), Smooth (Scale2x applied twice for 4x edge-smoothed
 * art, then smooth scaling).
 *
 * Shader (shader.c): a RetroArch shader from mods/shaders instead of the filter and internal resolution. Each shown
 * screen is drawn at its native size and runs through the shader into its place in the window, so the shader
 * sees one DS screen (as RetroArch shaders expect), not the gap between two. With shaders in mods/shaders, the
 * window uses SDL's OpenGL renderer (the one shaders can run on).
 *
 * Second screen window: the other screen in a window of its own, for a second monitor (DESIGN.md); each
 * window is a View, with its own renderer and textures.
 *
 * Window modes: windowed, borderless windowed (fullscreen on the desktop's mode), fullscreen (exclusive, at
 * the desktop's mode); F11 toggles between windowed and the last other mode. EGG_WINDOWED=1 (or a size) starts windowed
 * without changing the setting (automated runs). Framerate only paces the window's presentation (main.c):
 * the game keeps its own 60 Hz clock, so above 60 frames are shown again and below 60 some are skipped. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "display.h"
#include "button_art.h"
#include "gfx_font.h"
#include "gfx_mod.h"
#include "minimap.h"
#include "movie.h"
#include "rt.h"
#include "steam_edges.h"
#include "steam_presence.h"
#include "shader.h"
#include "single_screen.h"
#include "system_menu.h"
#include "ui_font.h"
#include "ui_text.h"
#include "attract.h"
#include "auto_battle.h"
#include "battle_list.h"
#include "battle_ui.h"
#include "code_hint.h"
#include "mm_ages.h"
#include "mm_arena_battle.h"
#include "mm_dialog.h"
#include "mm_touch.h"
#include "mm_draw.h"
#include "mm_hint.h"
#include "mm_start.h"
#include "modern_menu.h"
#include "touch_menu.h"
#include "screen_fit.h"
#include "second_display.h"
#include "android_files.h"
#include "video.h"
#include "vpad.h"
#if !defined(_WIN32) && !defined(__ANDROID__)
#include "icon_png.h"
#endif

#define WINDOW_SCALE 3
#define SMOOTH_SCALE 4
#define MESSAGE_MS 2000
#define RES_MAX 11
#define SCALE_MAX 8 /* HD art, at most (gfx_mod.c) */

enum { LAYOUT_TOP, LAYOUT_STACKED, LAYOUT_SIDE, LAYOUT_PORTRAIT, LAYOUT_COUNT };
#ifdef __ANDROID__
#define LAYOUT_CHOICES LAYOUT_COUNT
#else
#define LAYOUT_CHOICES LAYOUT_PORTRAIT /* Portrait turns a phone upright: Android's alone */
#endif
enum { WINDOW_WINDOWED, WINDOW_BORDERLESS, WINDOW_FULLSCREEN };
enum { FILTER_PIXEL, FILTER_SHARP, FILTER_SMOOTH, FILTER_LCD };
enum { ASPECT_ORIGINAL, ASPECT_5_3, ASPECT_16_9 };
static const char *const layout_names[LAYOUT_COUNT] = {"top", "stacked", "side", "portrait"};
static const char *const layout_labels[LAYOUT_COUNT] = {"Top screen only", "Screens stacked", "Screens side by side", "Portrait"};

/* ---- settings ---- */

typedef struct Setting {
    const char *key, *title;
    int count, value;
    const char *const *names;  /* in eggoftime.ini */
    const char *const *labels; /* in the menu (NULL: computed) */
} Setting;

static const char *const window_names[] = {"windowed", "borderless", "fullscreen"};
static const char *const window_labels[] = {"Windowed", "Borderless windowed", "Fullscreen"};
static const char *const res_names[RES_MAX + 1] = {"auto", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11"};
static const char *const aspect_names[] = {"original", "5x3", "16x9", "ultrawide", "fit"};
static const char *const aspect_labels[] = {"Original (4:3)", "5:3", "16:9", "Ultrawide (21:9)", "Fit screen"};
static const float aspect_ratios[] = {4.0f / 3, 5.0f / 3, 16.0f / 9, 21.0f / 9, 0}; /* 0: the window's */
static const char *const pixel_names[] = {"square", "snes"};
static const char *const pixel_labels[] = {"Square (DS)", "SNES (8:7)"};
static const char *const zoom_names[] = {"off", "90", "85", "77"};
static const char *const zoom_labels[] = {"Off", "90%", "85%", "77%"};
static const char *const zoom_ui_names[] = {"smaller", "original"};
static const char *const zoom_ui_labels[] = {"Smaller", "Original size"};
static const int zoom_totals[] = {0, 214, 226, VIDEO_ROWS_MAX}; /* rows of the picture (192 at the original scale; 214: 89.7%) */
static const char *const fps_names[] = {"30", "60", "90", "120", "144", "unlimited"};
static const char *const fps_labels[] = {"30", "60", "90", "120", "144", "Unlimited"};
static const char *const frameskip_names[] = {"off", "auto", "1", "2", "3"};
static const char *const frameskip_labels[] = {"Off", "Auto", "1", "2", "3"};
static const int fps_values[] = {30, 60, 90, 120, 144, 0};
static const char *const onoff_names[] = {"off", "on"};
static const char *const minimap_bg_names[] = {"off", "on", "shadow"}; /* "on": the parchment (as when it was on / off) */
static const char *const minimap_bg_labels[] = {"Off", "Parchment", "Shadow"};
static const char *const onoff_labels[] = {"Off", "On"};
static const char *const title_demo_names[] = {"both", "movie", "snes"};
static const char *const title_demo_labels[] = {"Both", "Movie", "SNES"};
static const char *const ui_style_names[] = {"modern", "snes", "ds"};
static const char *const pad_layout_names[] = {"modern", "classic"}, *const pad_layout_labels[] = {"Modern", "Classic"};
static const char *const ui_style_labels[] = {"Modern", "SNES", "DS"};
static const char *const ui_icon_names[] = {"snes", "ds"};
static const char *const ui_icon_labels[] = {"SNES like", "DS"};
static const char *const ui_opacity_names[] = {"50", "55", "60", "65", "70", "75", "80", "85", "90", "95", "100"};
static const char *const ui_opacity_labels[] = {"50%", "55%", "60%", "65%", "70%", "75%", "80%", "85%", "90%", "95%", "100%"};
static const char *const ui_element_names[] = {"icons", "kanji"};
static const char *const ui_element_labels[] = {"Icons", "Kanjis"};
#ifdef __ANDROID__
static const char *const second_names[] = {"auto", "bottom", "game", "top"};
static const char *const second_labels[] = {"Auto", "Bottom screen", "Game (TV)", "Top screen"};
#endif
static const char *const menu_screen_names[] = {"touch", "other"};
static const char *const yesno_names[] = {"no", "yes"};
static const char *const yesno_labels[] = {"No", "Yes"};
static const char *const filter_names[] = {"pixel", "sharp", "smooth", "lcd"};
static const char *const filter_labels[] = {"Off (Pixel)", "Sharp", "Smooth", "LCD (DS)"};
static const char *const color_names[] = {"ds", "light", "moderate", "strong"};
static const char *const color_labels[] = {"Original (DS)", "SNES light", "SNES moderate", "SNES strong"};
/* SNES gamma: the DS version's palette was brightened for the DS screen, so on a PC display it looks washed out.
 * Each channel is raised to an exponent: black and white stay, midtones darken and colors deepen. */
static const float color_exponents[] = {1.0f, 1.1f, 1.2f, 1.4f};
static const char *const language_names[] = {"english", "french"};
static const char *const language_labels[] = {"English", "Fran\xC3\xA7" "ais"}; /* each in its own language */
static const char *const language_jp_names[] = {"japanese", "english"};
static const char *const language_jp_labels[] = {"\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", "English"};
static const char *const ff_music_names[] = {"fast", "normal"};
static const char *const ff_music_labels[] = {"Sped up", "Normal speed"};
static const char *const ff_sound_names[] = {"all", "music"};
static const char *const ff_sound_labels[] = {"All", "Music only"};
static const char *const minimap_size_names[] = {"big", "medium", "small"};
static const char *const minimap_size_labels[] = {"Big", "Medium", "Small"};
static const float minimap_scales[] = {1.0f / 2, 3.0f / 8, 1.0f / 4}; /* of the panel on the bottom screen */
static const char *const multiplier_names[] = {"off", "2", "4", "8", "10"};
static const char *const multiplier_labels[] = {"Disabled", "x2", "x4", "x8", "x10"};
static const char *const off_names[] = {"off"};
/* The virtual pad's size (50% to 150%) and opacity (10% to 100%), in steps of 10% (vpad.c: display_pad_size, _opacity). */
static const char *const pad_size_names[] = {"50", "60", "70", "80", "90", "100", "110", "120", "130", "140", "150"};
static const char *const pad_size_labels[] = {"50%", "60%", "70%", "80%", "90%", "100%", "110%", "120%", "130%", "140%", "150%"};
static const char *const pad_opacity_names[] = {"10", "20", "30", "40", "50", "60", "70", "80", "90", "100"};
static const char *const pad_opacity_labels[] = {"10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%"};
/* The volumes, 0% to 100% in steps of 5%. */
#define VOLUMES 21
static const char *const volume_names[VOLUMES] = {"0", "5", "10", "15", "20", "25", "30", "35", "40", "45", "50", "55", "60", "65", "70", "75", "80", "85", "90", "95", "100"};
static const char *const volume_labels[VOLUMES] = {"0%", "5%", "10%", "15%", "20%", "25%", "30%", "35%", "40%", "45%", "50%", "55%", "60%", "65%", "70%", "75%", "80%", "85%", "90%", "95%", "100%"};
static const char *const font_size_names[] = {"default", "3", "3.5", "4", "4.5", "5", "5.5", "6", "6.5", "7", "7.5", "8", "8.5", "9", "9.5", "10", "10.5", "11", "11.5", "12", "12.5", "13", "13.5", "14"};
static const char *const font_size_labels[] = {"Default", "3 px", "3.5 px", "4 px", "4.5 px", "5 px", "5.5 px", "6 px", "6.5 px", "7 px", "7.5 px", "8 px", "8.5 px", "9 px", "9.5 px", "10 px", "10.5 px", "11 px", "11.5 px", "12 px", "12.5 px", "13 px", "13.5 px", "14 px"};
static const char **shader_names; /* "off", then shader_key() of each listed shader */
static const char *const steam_lang_default[] = {"en"};
static const char **steam_lang_names; /* the Steam copy's translations (se_language) */
static char saved_steam_lang[16] = "en", steam_path[1024]; /* as eggoftime.ini has them */

static Setting settings[SET_COUNT] = {
    /* The DS's system language, which the game reads at power-on (boot.c): changes apply at the next start. */
    [SET_LANGUAGE] = {"language", "Language", 2, LANGUAGE_ENGLISH, language_names, language_labels},
    [SET_LANGUAGE_JP] = {"languagejp", "Language", 2, LANGUAGE_JP_JAPANESE, language_jp_names, language_jp_labels},
    [SET_WINDOW] = {"window", "Window mode", 3, WINDOW_BORDERLESS, window_names, window_labels},
    [SET_LAYOUT] = {"layout", "Layout", LAYOUT_COUNT, EGG_SINGLE_SCREEN ? LAYOUT_TOP : LAYOUT_STACKED, layout_names, layout_labels}, /* also F2 */
    /* The other DS screen in a window of its own, for a second monitor; the main window shows the top only. */
#ifdef __ANDROID__
    /* A display beside the phone's (EggActivity): the DS bottom screen there, or the game as the PC shows it with the
     * phone showing the bottom screen and the pad (a TV); Auto: the game on a plugged in or cast display. */
    [SET_SECOND] = {"seconddisplay", "Second display", 4, 0, second_names, second_labels},
#else
    [SET_SECOND] = {"secondscreen", "Second screen window", 2, 0, onoff_names, onoff_labels},
#endif
    [SET_RESOLUTION] = {"resolution", "Internal resolution", RES_MAX + 1, 0, res_names, NULL},
    [SET_ASPECT] = {"aspect", "Aspect ratio", 5, ASPECT_16_9, aspect_names, aspect_labels},
    [SET_PIXEL] = {"pixelshape", "Pixel shape", 2, 0, pixel_names, pixel_labels},
    /* Zoom out: more rows in the same place, in the field and the world map (video.c). */
    [SET_ZOOM] = {"zoomout", "Zoom out", 4, 0, zoom_names, zoom_labels},
    /* Zoomed out, the text boxes and the battle HUD: zoomed out too, or at their original size (draw_ui). */
    [SET_ZOOM_UI] = {"zoomtext", "Zoomed out text", 2, 0, zoom_ui_names, zoom_ui_labels},
    /* Widescreen in rooms narrower than the view: No leaves the room as it is, black beside it (video.c). */
    [SET_FILL] = {"fillsides", "Fill screen sides", 2, 0, yesno_names, yesno_labels},
    /* The bottom screen's map, small, over the main screen (single_screen.c). */
    [SET_MINIMAP] = {"minimap", "Minimap", 2, 1, onoff_names, onoff_labels},
    [SET_MINIMAP_SIZE] = {"minimapsize", "Minimap size", 3, 1, minimap_size_names, minimap_size_labels},
    /* Off: the map alone (minimap.c); Shadow: the map alone on a translucent black rounded square. */
    [SET_MINIMAP_BG] = {"minimapbg", "Minimap background", 3, MINIMAP_BG_SHADOW, minimap_bg_names, minimap_bg_labels},
    [SET_FRAMERATE] = {"framerate", "Framerate", 6, 1, fps_names, fps_labels},
    [SET_VSYNC] = {"vsync", "V-Sync", 2, 1, onoff_names, onoff_labels},
    /* Frames the game runs without drawing them (video.c): Auto when it falls behind the clock (phones: the game at
     * full speed, fewer pictures), else 1 to 3 of every 2 to 4. */
#ifdef __ANDROID__
    [SET_FRAMESKIP] = {"frameskip", "Frame skip", 5, 1, frameskip_names, frameskip_labels},
#else
    [SET_FRAMESKIP] = {"frameskip", "Frame skip", 5, 0, frameskip_names, frameskip_labels},
#endif
    [SET_FILTER] = {"filter", "Graphics filter", 4, FILTER_SHARP, filter_names, filter_labels},
    [SET_SHADER] = {"shader", "Shader", 1, 0, off_names, NULL}, /* the list: list_shaders */
    [SET_COLOR] = {"color", "Color", 4, 1, color_names, color_labels},
    [SET_MODS] = {"mods", "Mods", 2, 1, onoff_names, onoff_labels}, /* replacement cutscenes and music (movie.c, music.c) */
    /* The letters of a font file in mods/graphics/fonts: 100% fits the font's line (gfx_font.c). */
    [SET_FONT_BIG] = {"fontbig", "Big font size", 24, 0, font_size_names, font_size_labels},
    [SET_FONT_SMALL] = {"fontsmall", "Small font size", 24, 0, font_size_names, font_size_labels},
    /* Fast forward (main.c, sched.c); Normal speed keeps the music sequences on the host's clock (snd.c). */
    [SET_FF_MUSIC] = {"ffmusic", "Fast forward music", 2, FF_MUSIC_FAST, ff_music_names, ff_music_labels},
    /* Music only mutes every channel but the BGM players' while fast forwarding (snd.c). */
    [SET_FF_SOUND] = {"ffsound", "Fast forward sound", 2, FF_SOUND_ALL, ff_sound_names, ff_sound_labels},
    /* The background's flash on critical hits (patches.c). */
    [SET_BATTLE_FLASH] = {"battleflash", "Battle flashes", 2, 1, onoff_names, onoff_labels},
    /* At power-on, the "Licensed by Nintendo" and Square Enix logos left out, and the intro movie (patches.c). */
    [SET_SKIP_LOGOS] = {"skiplogos", "Skip intro logos", 2, 0, onoff_names, onoff_labels},
    [SET_SKIP_MOVIE] = {"skipintro", "Skip intro movie", 2, 0, onoff_names, onoff_labels},
    /* What the title plays left alone: the intro movie, the SNES version's demo (attract.c), or one and then the other. */
    [SET_TITLE_DEMO] = {"titledemo", "Title demo", 3, TITLE_DEMO_BOTH, title_demo_names, title_demo_labels},
    /* The resume point (resume.c): Off writes none and asks nothing at the start; one already written stays. */
    [SET_RESUME] = {"resume", "Resume point", 2, 1, onoff_names, onoff_labels},
    /* The game shown in Discord with the area, era and party (discord_presence.c). */
    [SET_DISCORD] = {"discord", "Discord status", 2, 1, onoff_names, onoff_labels},
    /* The game's menus and System Settings in the runtime's own design (modern_menu.c); SNES: the Main Menu as that version
     * had it, the rest as Modern; DS: the game's, the steel one. */
    [SET_UI_STYLE] = {"uistyle", "UI Style", 3, UI_MODERN, ui_style_names, ui_style_labels},
    [SET_UI_ICONS] = {"uiicons", "Menu icons", 2, 0, ui_icon_names, ui_icon_labels}, /* the SNES menu's */
    [SET_UI_OPACITY] = {"uiopacity", "Panel opacity", 11, 5, ui_opacity_names, ui_opacity_labels}, /* 75% */
    /* The modern menus' clock turning, and their elements as the game's pictures or its Japanese signs (mm_draw.c). */
    [SET_UI_CLOCK] = {"uiclock", "Clock animation", 2, 1, onoff_names, onoff_labels},
    [SET_UI_ELEMENTS] = {"uielements", "Element symbols", 2, 0, ui_element_names, ui_element_labels},
    /* The virtual pad's extra buttons (vpad.c), on phones: host actions, off unless chosen. */
    /* Modern: the menus' style, icons on the extra buttons; Classic: grey, with words. Not the battle UI's look. */
    [SET_MENU_SCREEN] = {"settingsscreen", "System Settings", 2, 0, menu_screen_names, menu_screen_names},
    [SET_PAD_LAYOUT] = {"padlayout", "Pad: Layout", 2, PAD_MODERN, pad_layout_names, pad_layout_labels},
    [SET_PAD_SIZE] = {"padsize", "Pad: Buttons size", 11, 5, pad_size_names, pad_size_labels},
    [SET_PAD_OPACITY] = {"padopacity", "Pad: Buttons opacity", 10, 9, pad_opacity_names, pad_opacity_labels},
    [SET_PAD_SAVE] = {"padsave", "Pad: Quick save", 2, 0, onoff_names, onoff_labels},
    [SET_PAD_LOAD] = {"padload", "Pad: Quick load", 2, 0, onoff_names, onoff_labels},
    [SET_PAD_MENU] = {"padmenu", "Pad: System Settings", 2, 0, onoff_names, onoff_labels},
    [SET_PAD_FF] = {"padff", "Pad: Fast forward", 2, 0, onoff_names, onoff_labels},
    /* Master scales both others; Music also the cutscenes' sound (snd.c, movie.c). */
    [SET_VOL_MASTER] = {"volumemaster", "Master volume", VOLUMES, VOLUMES - 1, volume_names, volume_labels},
    [SET_VOL_MUSIC] = {"volumemusic", "Music volume", VOLUMES, VOLUMES - 1, volume_names, volume_labels},
    [SET_VOL_EFFECTS] = {"volumeeffects", "Effects volume", VOLUMES, VOLUMES - 1, volume_names, volume_labels},
    /* The Steam version, read from the player's own copy (steam_edges.c), listed once one is connected. Import extended
     * maps: in widescreen, beside the rooms, the tiles the Steam release draws there. The others are still to come. */
    [SET_STEAM] = {"steamedges", "Import extended maps", 2, 1, yesno_names, yesno_labels},
    [SET_STEAM_ACHIEVEMENTS] = {"steamachievements", "Trigger Steam achievements", 2, 1, yesno_names, yesno_labels},
    [SET_STEAM_MOVIES] = {"steammovies", "Override cutscenes", 2, 1, yesno_names, yesno_labels},
    [SET_STEAM_MUSIC] = {"steammusic", "Override music", 2, 1, yesno_names, yesno_labels},
    [SET_STEAM_SOUNDS] = {"steamsounds", "Override sounds", 2, 1, yesno_names, yesno_labels},
    [SET_STEAM_TEXT] = {"steamtext", "Use Steam translation", 2, 0, yesno_names, yesno_labels},
    [SET_STEAM_LANG] = {"steamlang", "Translation language", 1, 0, steam_lang_default, NULL}, /* the list: list_steam_languages */
    /* Cheats (cheats.c): EXP and TP won in battle multiplied, the party's HP and MP kept full, the gold at its most,
     * enemies waiting while a command is chosen. */
    [SET_CHEAT_EXP] = {"cheatexp", "EXP multiplier", 5, 0, multiplier_names, multiplier_labels},
    [SET_CHEAT_TP] = {"cheattp", "TP multiplier", 5, 0, multiplier_names, multiplier_labels},
    [SET_CHEAT_HP] = {"cheathp", "Infinite HP", 2, 0, onoff_names, onoff_labels},
    [SET_CHEAT_MP] = {"cheatmp", "Infinite MP", 2, 0, onoff_names, onoff_labels},
    [SET_CHEAT_GOLD] = {"cheatgold", "Infinite money", 2, 0, onoff_names, onoff_labels},
    [SET_CHEAT_TURNS] = {"cheatturns", "Turn-based battles", 2, 0, onoff_names, onoff_labels},
    [SET_CHEAT_ENCOUNTERS] = {"cheatencounters", "No random encounters", 2, 0, onoff_names, onoff_labels},
};
#define SETTING(id) (settings[id].value)

/* A window and what it draws with: the main window, or the second screen window (SDL textures belong to one
 * renderer). Screens: top, bottom, main, party; internal: N x the layout. */
typedef struct View {
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *native[7], *smooth[7], *internal; /* top, bottom, main, party, still, UI (zoom out), battle UI */
    SDL_Texture *hd_tex[7]; /* the screens' HD art (graphics mods), drawn over them: transparent where they have none */
    int hd_k[7];            /* its scale; 0: not drawn */
    SDL_Rect hd_rect[7];    /* the part of hd_tex last drawn (native pixels); the rest is transparent */
    SDL_Texture *lcd_mask;  /* LCD filter: one pixel's grid at lcd_mask_n */
    int lcd_mask_n;
} View;

static View primary, secondary; /* secondary.win: NULL while Second screen window is off */
static int swapped;
static int last_full = WINDOW_BORDERLESS; /* F11 from windowed returns here */
static int force_windowed;                /* EGG_WINDOWED */
static SDL_Rect second_rect;              /* the second window's last windowed place (w 0: none yet) */
static Uint64 second_moved;               /* when it was moved or resized (saved half a second later) */
static SDL_Texture *shader_in[2], *shader_out[2];      /* per screen: its picture, then shaded at its window size */
static uint64_t shader_frames;
static char saved_shader[1024];                        /* eggoftime.ini's shader, until the list is known */
static int party_on;                                   /* the party layer is shown (camera smoothing) */
static int still_on;                                   /* the still layer is shown (camera smoothing) */
static int still_over;                                 /* it is the world map's clouds: over the picture, slid */
static int still_slid;                                 /* or Zeal's: under the picture, slid */
static float still_x, still_y;                         /* and moved this much more (between their whole pixels) */
static int ui_on;                                      /* the UI layer is shown (zoom out) */
/* The one-screen DS-mode battle UI (battle_ui.c): its layer over the picture, bui_w x bui_h (the picture's shown
 * columns and rows; with Zoomed out text at Original size, 192 rows stretched to the picture's height), and its
 * hits, made from the bottom screen with each new frame. Main thread. */
static uint32_t bui_px[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];
static int bui_on, bui_w = SCREEN_W, bui_h = SCREEN_H, bui_n;
static int tm_on; /* the layer holds System Settings' touch screen (touch_menu.c) instead */
static BuiHit bui_hits[32];
static BuiState bui_state;
static const uint32_t *bui_bottom; /* the bottom screen the hits are of (main.c's copy, kept between frames) */
static int main_w = SCREEN_W;                          /* the main screen's width (widescreen) */
static int main_h = SCREEN_H;                          /* its rows (more when zoomed out) */
static int main_guard;                                 /* hidden columns each side of it (camera smoothing) */
static int main_guard_rows;                            /* hidden rows above and below it (camera smoothing) */
static float slide_x, slide_y;                         /* camera smoothing: where the view is shown from */
static int asked_margin, asked_guard;                  /* last margin requested from the renderer */
static int asked_zoom_rows, asked_zoom_margin;         /* and for the zoomed out scenes */
static int reupload;                                   /* the filter changed: upload the screens again */
static uint32_t scale2x_tmp[VIDEO_LINE_MAX * 2 * VIDEO_ROWS_MAX * 2];
static uint32_t scaled[VIDEO_LINE_MAX * SMOOTH_SCALE * VIDEO_ROWS_MAX * SMOOTH_SCALE];
static uint32_t corrected[VIDEO_LINE_MAX * VIDEO_ROWS_MAX]; /* a screen with the Color setting applied */
static uint32_t *hd_px;                               /* a screen being drawn from HD art */
static const VideoHdFrame *hd_frame;                   /* the sources of the screens being uploaded */
static uint8_t gamma_lut[256];
static int gamma_lut_for = -1;                         /* the Color value gamma_lut was built for */
static char ini_path[1024];
static char capture_path[1024]; /* save the next presented window here (bring-up aid) */
/* The message box (display_message): drawn into message_px with the runtime's pixel font, which has the menu's
 * languages. */
#define MESSAGE_W 400
#define MESSAGE_H 16
static char message[128];
static uint32_t message_px[MESSAGE_W * MESSAGE_H];
static int message_w, message_dirty, message_bottom; /* message_bottom: display_hint's place */
static Uint64 message_until;
static SDL_Texture *message_tex;
/* The popup (display_popup): drawn into popup_px with the runtime's pixel font, shown scaled like the message box. */
#define POPUP_W 200
#define POPUP_H 41
#define POPUP_SLIDE_MS 250
static uint32_t popup_px[POPUP_W * POPUP_H];
static int popup_w, popup_dirty;
static Uint64 popup_from, popup_until;
static SDL_Texture *popup_tex;
static SDL_Texture *minimap_tex; /* the bottom screen's map panel (main window) */

static void message_changed(unsigned ms) {
    message_w = SDL_min(ui_text_width(message) + 8, MESSAGE_W);
    for (int i = 0; i < message_w * MESSAGE_H; i++) message_px[i] = 0xB4000000u;
    ui_draw_text_in(message_px, message_w, message, 4, 4, 0xFFFFFFFFu);
    message_dirty = 1;
    message_until = SDL_GetTicks() + ms;
}

static void show_message(const char *fmt, const char *arg) {
    snprintf(message, sizeof message, fmt, arg);
    message_bottom = 0;
    message_changed(MESSAGE_MS);
}

int display_screen_keyboard_shown(void) { return primary.win && SDL_ScreenKeyboardShown(primary.win); }

void display_text_input(int on) {
    rt_log("text input %s", on ? "on" : "off");
    if (on) SDL_StartTextInput(primary.win);
    else SDL_StopTextInput(primary.win);
}

void display_message(const char *text, unsigned ms) {
    snprintf(message, sizeof message, "%s", text);
    message_bottom = 0;
    message_changed(ms);
}

void display_hint(const char *text, unsigned ms) {
    snprintf(message, sizeof message, "%s", text);
    message_bottom = 1;
    message_changed(ms);
}

/* The size of a system message's pixels: by the window's shorter side, so Portrait's are not larger than the same
 * screen's on its side, and small enough for a box this wide to fit. */
static float message_scale(int ww, int wh, int w) {
    float k = SDL_max(2.0f, SDL_floorf((float)SDL_min(ww, wh) / 270.0f));
    return SDL_max(1.0f, SDL_min(k, SDL_floorf((float)ww / (float)(w + 8))));
}

/* The last change, scaled with the window, top left on a dark box. */
static void draw_message(void) {
    if (!message[0] || SDL_GetTicks() >= message_until) return;
    int ww, wh;
    SDL_Renderer *ren = primary.ren;
    if (!message_tex) {
        message_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, MESSAGE_W, MESSAGE_H);
        if (!message_tex) return;
        SDL_SetTextureBlendMode(message_tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(message_tex, SDL_SCALEMODE_NEAREST);
    }
    if (message_dirty) {
        SDL_UpdateTexture(message_tex, &(SDL_Rect){0, 0, message_w, MESSAGE_H}, message_px, message_w * 4);
        message_dirty = 0;
    }
    SDL_GetRenderOutputSize(ren, &ww, &wh);
    float k = message_scale(ww, wh, message_w);
    float x = message_bottom ? SDL_roundf((ww - message_w * k) / 2) : 4 * k;
    float y = message_bottom ? wh - (MESSAGE_H + 8) * k : 4 * k;
    SDL_RenderTexture(ren, message_tex, &(SDL_FRect){0, 0, (float)message_w, MESSAGE_H},
                      &(SDL_FRect){x, y, message_w * k, MESSAGE_H * k});
}

/* The code doors' hint (code_hint.h): its lines on a dark box at the window's bottom left, scaled like the message
 * box, drawn again when its lines change (the mapping or the icons changed). */
static void draw_code_hint(void) {
    enum { W = 120, LINE = 11, MAX = 8 };
    static uint32_t px[W * (LINE * MAX + 6)];
    static char drawn[512];
    static int w, h;
    static SDL_Texture *tex;
    const char *lines[MAX];
    int n = ch_lines(lines, MAX);
    if (!n) return;
    char now[512] = "";
    for (int i = 0; i < n; i++) SDL_strlcat(now, lines[i], sizeof now), SDL_strlcat(now, "|", sizeof now);
    SDL_Renderer *ren = primary.ren;
    if (!tex) {
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, W, (int)(SDL_arraysize(px) / W));
        if (!tex) return;
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
        drawn[0] = 0;
    }
    if (strcmp(now, drawn)) {
        SDL_strlcpy(drawn, now, sizeof drawn);
        w = 0, h = n * LINE + 5;
        for (int i = 0; i < n; i++) w = SDL_max(w, ui_text_width(lines[i]) + 10);
        w = SDL_min(w, W);
        for (int i = 0; i < w * h; i++) px[i] = 0xB4000000u;
        for (int i = 0; i < n; i++) ui_draw_text_in(px, w, lines[i], 5, 4 + i * LINE + (i ? 1 : 0), i ? 0xFFFFFFFFu : 0xFF80E0FFu /* light yellow */);
        SDL_UpdateTexture(tex, &(SDL_Rect){0, 0, w, h}, px, w * 4);
    }
    int ww, wh;
    SDL_GetRenderOutputSize(ren, &ww, &wh);
    float k = message_scale(ww, wh, w);
    SDL_RenderTexture(ren, tex, &(SDL_FRect){0, 0, (float)w, (float)h}, &(SDL_FRect){4 * k, wh - (h + 4) * k, w * k, h * k});
}

void display_popup(const uint32_t *image, int size, const char *line1, const char *line2, unsigned ms) {
    enum { PAD = 6, GAP = 6 };
    size = image ? SDL_min(size, POPUP_H - 2 * PAD) : 0;
    int tx = PAD + (size ? size + GAP : 0), tw = POPUP_W - tx - PAD;
    char a[128], b[128];
    snprintf(a, sizeof a, "%s", line1);
    snprintf(b, sizeof b, "%s", line2);
    for (char *t = a; ui_text_width(t) > tw;) t[strlen(t) - 1] = 0; /* cut to the widest popup */
    for (char *t = b; ui_text_width(t) > tw;) t[strlen(t) - 1] = 0;
    popup_w = tx + SDL_max(ui_text_width(a), ui_text_width(b)) + PAD;
    for (int y = 0; y < POPUP_H; y++) { /* a dark translucent panel with a light rim and a teal line at the top */
        for (int x = 0; x < popup_w; x++) {
            int rim = x == 0 || y == 0 || x == popup_w - 1 || y == POPUP_H - 1;
            popup_px[y * popup_w + x] = y < 2 ? 0xFFADC618u : rim ? 0xF0707070u : 0xE0201C18u;
        }
    }
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            uint32_t c = image[y * size + x], *d = &popup_px[(PAD + 1 + y) * popup_w + PAD + x], al = c >> 24, out = 0;
            for (int k = 0; k < 32; k += 8) out |= (((c >> k & 0xFF) * al + (*d >> k & 0xFF) * (255 - al)) / 255) << k;
            *d = out | 0xFF000000u;
        }
    }
    ui_draw_text_in(popup_px, popup_w, a, tx, 10, 0xFFFFFFFFu);
    ui_draw_text_in(popup_px, popup_w, b, tx, 23, 0xFFB0B0B0u);
    popup_from = SDL_GetTicks();
    popup_until = popup_from + ms;
    popup_dirty = 1;
}

/* The popup, top right, scaled as the message box is, sliding in from the right edge and back out. */
static void draw_popup(void) {
    Uint64 now = SDL_GetTicks();
    if (!popup_w || now >= popup_until) return;
    SDL_Renderer *ren = primary.ren;
    if (!popup_tex) {
        popup_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, POPUP_W, POPUP_H);
        if (!popup_tex) return;
        SDL_SetTextureBlendMode(popup_tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(popup_tex, SDL_SCALEMODE_NEAREST);
    }
    if (popup_dirty) {
        SDL_UpdateTexture(popup_tex, &(SDL_Rect){0, 0, popup_w, POPUP_H}, popup_px, popup_w * 4);
        popup_dirty = 0;
    }
    int ww, wh;
    SDL_GetRenderOutputSize(ren, &ww, &wh);
    float k = message_scale(ww, wh, popup_w), w = popup_w * k;
    Uint64 edge = SDL_min(now - popup_from, popup_until - now); /* ms from the nearer end */
    float in = edge >= POPUP_SLIDE_MS ? 1.0f : (float)edge / POPUP_SLIDE_MS;
    in = 1 - (1 - in) * (1 - in); /* eased */
    SDL_FRect dst = {ww - (4 * k + w) * in, 4 * k, w, POPUP_H * k};
    SDL_RenderTexture(ren, popup_tex, &(SDL_FRect){0, 0, (float)popup_w, POPUP_H}, &dst);
}

static int lookup(const char *const *names, int n, const char *v) {
    for (int i = 0; i < n; i++) {
        if (!strcmp(names[i], v)) return i;
    }
    return -1;
}

#ifdef __ANDROID__
static int framerate_read; /* the ini has a Framerate (else the first start's: display_init) */
#endif

static const char *const pad_places_key[2] = {"padplaces", "padplacesup"}; /* Customize's, across and upright */

static void load_settings(void) {
#ifdef __ANDROID__
    framerate_read = 0;
#endif
    FILE *f = fopen(ini_path, "r");
    if (!f) return;
    char line[1100], key[32];
    while (fgets(line, sizeof line, f)) {
        int at = -1;
        if (sscanf(line, " %31[a-z] = %n", key, &at) != 1 || at < 0) continue;
        char *val = line + at;
        size_t len = strcspn(val, "\r\n");
        while (len && (val[len - 1] == ' ' || val[len - 1] == '\t')) len--;
        val[len] = 0;
        int v;
        if (!strcmp(key, "shader")) snprintf(saved_shader, sizeof saved_shader, "%s", val);
        if (!strcmp(key, "steamlang")) snprintf(saved_steam_lang, sizeof saved_steam_lang, "%s", val);
        if (!strcmp(key, "steampath")) snprintf(steam_path, sizeof steam_path, "%s", val);
        for (int up = 0; up < 2; up++) if (!strcmp(key, pad_places_key[up])) vpad_places_read(up, val);
        if (!strcmp(key, "swap")) swapped = val[0] == '1';
        else if (!strcmp(key, "secondplace")) {
            SDL_Rect r;
            if (sscanf(val, "%d , %d , %d , %d", &r.x, &r.y, &r.w, &r.h) == 4 && r.w > 0 && r.h > 0) second_rect = r;
        }
        for (int i = 0; i < SET_COUNT; i++) {
            if (!strcmp(key, settings[i].key) && (v = lookup(settings[i].names, settings[i].count, val)) >= 0) {
                settings[i].value = v;
#ifdef __ANDROID__
                framerate_read |= i == SET_FRAMERATE;
#endif
            }
        }
    }
    fclose(f);
    if (SETTING(SET_LAYOUT) >= LAYOUT_CHOICES) SETTING(SET_LAYOUT) = LAYOUT_STACKED; /* Portrait off Android */
}

static void save_settings(void) {
    FILE *f = fopen(ini_path, "w");
    if (!f) return;
    fprintf(f, "# Egg of Time display settings (System Settings menu; F2 layout, F3 swap screens, F4 filter)\n");
    fprintf(f, "swap = %d\n", swapped);
    if (second_rect.w) fprintf(f, "secondplace = %d, %d, %d, %d\n", second_rect.x, second_rect.y, second_rect.w, second_rect.h);
    if (steam_path[0]) fprintf(f, "steampath = %s\n", steam_path);
    for (int up = 0; up < 2; up++) {
        char places[512];
        if (vpad_places_write(up, places, sizeof places)) fprintf(f, "%s = %s\n", pad_places_key[up], places);
    }
    for (int i = 0; i < SET_COUNT; i++) {
        /* without the copy, the translation chosen with it is kept */
        const char *v = i == SET_STEAM_LANG && !steam_lang_names ? saved_steam_lang : settings[i].names[settings[i].value];
        fprintf(f, "%s = %s\n", settings[i].key, v);
    }
    fclose(f);
}

/* What a crash report needs to be read: every setting at the start (each change is logged as it is made), and what
 * draws. */
static void log_settings(void) {
    char line[2048];
    int n = snprintf(line, sizeof line, "settings: swap %d", swapped);
    for (int i = 0; i < SET_COUNT && n < (int)sizeof line; i++)
        n += snprintf(line + n, sizeof line - (size_t)n, ", %s %s", settings[i].key, settings[i].names[settings[i].value]);
    rt_log("%s", line);
}

static void log_renderer(SDL_Window *win, SDL_Renderer *ren) {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(win, &w, &h);
    const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
    rt_log("renderer: %s, window %d x %d, screen %d x %d at %.0f Hz", SDL_GetRendererName(ren), w, h, m ? m->w : 0, m ? m->h : 0,
           m ? m->refresh_rate : 0);
#ifdef _WIN32
    DISPLAY_DEVICEA d = {.cb = sizeof d};
    for (DWORD i = 0; EnumDisplayDevicesA(NULL, i, &d, 0); i++) {
        static const char root[] = "\\Registry\\Machine\\";
        char version[64] = "unknown";
        DWORD size = sizeof version;
        if (!(d.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
        if (!SDL_strncasecmp(d.DeviceKey, root, sizeof root - 1))
            RegGetValueA(HKEY_LOCAL_MACHINE, d.DeviceKey + sizeof root - 1, "DriverVersion", RRF_RT_REG_SZ, NULL, version, &size);
        rt_log("graphics card: %s, driver %s", d.DeviceString, version);
    }
#endif
}

/* ---- geometry ---- */

/* The view's layout: with the second screen window, each window shows one screen, the second window the one the
 * main window does not. */
/* Second display: Top screen (a dual-screen add-on above the device): SDL's window moves there as in TV mode and shows
 * the top screen alone, as wide as single screen (Aspect ratio, zoom); the device's own screen shows the bottom one, its
 * touches the DS touch. */
static int top_away(void) { return second_display_moved() && SETTING(SET_SECOND) == 3; }
/* The other screen elsewhere: in the PC's second window, or on an Android second display or device screen. */
static int screen_elsewhere(void) { return secondary.win || second_display_on() || top_away(); }
/* TV mode: the TV lies flat, Portrait (stacked upright) shows stacked there. */
static int view_layout(const View *v) {
    int l = v == &primary && !screen_elsewhere() ? SETTING(SET_LAYOUT) : LAYOUT_TOP;
    return l == LAYOUT_PORTRAIT && second_display_tv() ? LAYOUT_STACKED : l;
}
static int view_swapped(const View *v) { return !second_display_on() && !top_away() && (swapped ^ (v == &secondary)); } /* the other display keeps the bottom screen */

/* Top-only shows the main screen. */
static int main_shown(const View *v) { return view_layout(v) == LAYOUT_TOP && !view_swapped(v); }

/* Stacked, or Portrait (stacked upright): the top screen over the bottom one. */
static int stacked(int l) { return l == LAYOUT_STACKED || l == LAYOUT_PORTRAIT; }

/* A pixel's width to its height in the view (Pixel shape). The bottom screen alone keeps the DS's: the SNES had none. */
static float pixel_width(const View *v) {
    return SETTING(SET_PIXEL) && !(view_layout(v) == LAYOUT_TOP && view_swapped(v)) ? 8.0f / 7 : 1;
}

static void content_size(const View *v, int *w, int *h) {
    int l = view_layout(v);
    *w = l == LAYOUT_SIDE ? SCREEN_W * 2 : main_shown(v) ? main_w - 2 * main_guard : SCREEN_W;
    *h = stacked(l) ? SCREEN_H * 2 : main_shown(v) ? main_h - 2 * main_guard_rows : SCREEN_H;
}

/* The view runs the chosen shader (the main window only: the second window uses the graphics filter). */
static int view_shader(const View *v) { return v == &primary && SETTING(SET_SHADER) != 0; }

/* Camera smoothing (framerates above 60): between game frames, the field picture is shown slid back toward
 * where the camera was, by the fraction of the frame still to come (main.c), so scrolling moves on every
 * window frame and at sub-pixel steps of the internal resolution. Background and sprites move together, nothing
 * is blended. The renderer draws VIDEO_SLIDE_MAX hidden columns each side for it and VIDEO_SLIDE_ROWS hidden rows
 * above and below; a vertical slide beyond those (the camera's few big steps) repeats the edge row. */
static int camera_smoothing(void) { return fps_values[SETTING(SET_FRAMERATE)] != 60 && fps_values[SETTING(SET_FRAMERATE)] != 30; }

/* The main window shows the main screen of a layout that can be wide: single screen mode's, or the top screen
 * beside the second window or a second display (its field is as wide as in single screen mode). */
static int wide_view(void) { return (ss_enabled() || screen_elsewhere()) && main_shown(&primary); }

#define WIDE_MARGIN_MAX (96 + VIDEO_SLIDE_MAX) /* 21:9 at 192 rows, with camera smoothing's hidden columns */

/* The part of the renderer's output the picture may use (render pixels): all of it, but on Android only the window's
 * safe area when not in wide single-screen/second-display mode (e.g. portrait, clear of the status bar and cutout). */
static SDL_Rect output_area(SDL_Renderer *ren) {
    int ww, wh;
    SDL_GetRenderOutputSize(ren, &ww, &wh);
    SDL_Rect r = {0, 0, ww, wh};
#ifdef __ANDROID__
    if (!wide_view()) {
        SDL_Window *win = SDL_GetRenderWindow(ren);
        SDL_Rect s;
        int pw, ph;
        if (win && SDL_GetWindowSafeArea(win, &s) && SDL_GetWindowSize(win, &pw, &ph) && pw > 0 && ph > 0 && s.w > 0 && s.h > 0)
            r = (SDL_Rect){s.x * ww / pw, s.y * wh / ph, s.w * ww / pw, s.h * wh / ph};
    }
#endif
    return r;
}

/* The chosen aspect ratio, in columns to rows; wider pixels take fewer columns, down to the screen's own. */
static float view_ratio(void) {
    float ratio = aspect_ratios[SETTING(SET_ASPECT)];
    if (ratio == 0) {
        SDL_Rect a = output_area(primary.ren);
        int ww = a.w, wh = a.h;
        ratio = wh > 0 ? (float)ww / wh : 4.0f / 3;
    }
    return SDL_max(ratio / pixel_width(&primary), SDL_min(ratio, 4.0f / 3));
}

/* Columns beyond each side of the top screen for the chosen aspect ratio (only the main screen shows them). */
static int wide_margin(void) {
    if (!wide_view()) return 0;
    return SDL_clamp(((int)SDL_lroundf(SCREEN_H * view_ratio()) - SCREEN_W) / 2, 0, WIDE_MARGIN_MAX);
}

/* Zoom out: rows above and below the top screen and the columns each side, guard columns and rows included: the same
 * shape as the aspect ratio, as far as the BG maps' 512 columns go (a wider ratio then zooms out less). The BG maps' rows
 * have no room for guard rows beyond VIDEO_ROWS_MAX, so with those the most zoomed out view shows fewer rows (240, 80%).
 * Not zoomed out, the guard rows alone. */
static void zoom_view(int guard, int *rows, int *margin) {
    *rows = *margin = 0;
    if (!wide_view()) return;
    int guard_rows = guard ? VIDEO_SLIDE_ROWS : 0;
    int total = zoom_totals[SETTING(SET_ZOOM)], most = SCREEN_W + 2 * (VIDEO_MARGIN_MAX - guard);
    float ratio = view_ratio();
    if (total * ratio > most) total = (int)((float)most / ratio);
    if (video_zoom_cap() && total > video_zoom_cap()) total = video_zoom_cap(); /* the room's limit (ws_fill_margins) */
    int shown = total > SCREEN_H + 1 ? SDL_min((total - SCREEN_H) / 2, (VIDEO_ROWS_MAX - SCREEN_H) / 2 - guard_rows) : 0;
    *rows = shown + guard_rows;
    if (!*rows) return;
    *margin = shown ? SDL_clamp(((int)SDL_lroundf((float)(SCREEN_H + 2 * shown) * ratio) - SCREEN_W) / 2 + guard, 0, VIDEO_MARGIN_MAX)
                    : SDL_min(wide_margin() + guard, WIDE_MARGIN_MAX);
}

/* Where a screen goes in the view's layout, in native pixels; screen 0 = top, 1 = bottom. 0 when it is not
 * shown there. */
static int screen_slot(const View *v, int screen, int *x, int *y) {
    int slot = screen ^ view_swapped(v), l = view_layout(v); /* position: 0 first (top/left), 1 second */
    if (!v->win || (l == LAYOUT_TOP && slot != 0)) return 0;
    *x = slot && l == LAYOUT_SIDE ? SCREEN_W : 0;
    *y = slot && stacked(l) ? SCREEN_H : 0;
    return 1;
}

/* Where the layer over a screen goes (battle UI, System Settings by touch), in native pixels: the main screen alone
 * whole, else the top screen (or the bottom one, where only it is shown). 0 when the view shows neither. */
static int layer_rect(const View *v, int *x, int *y, int *w, int *h) {
    if (main_shown(v)) {
        content_size(v, w, h);
        return screen_slot(v, 0, x, y);
    }
    *w = SCREEN_W, *h = SCREEN_H;
    return screen_slot(v, 0, x, y) || screen_slot(v, 1, x, y);
}

static SDL_FRect dest_rect(const View *v);

/* Where System Settings by touch goes in the window (render coordinates): the rows of the layer's screen, the
 * window's whole width (phones are wider than the picture). 0 when the view shows no screen. */
static int menu_rect(const View *v, SDL_FRect *r) {
    int x, y, w, h, cw, ch, ww, wh;
    if (!layer_rect(v, &x, &y, &w, &h)) return 0;
    content_size(v, &cw, &ch);
    SDL_Rect a = output_area(v->ren);
    ww = a.w, wh = a.h;
    (void)wh;
    SDL_FRect d = dest_rect(v);
    *r = (SDL_FRect){(float)a.x, d.y + (float)y * d.h / ch, (float)ww, (float)h * d.h / ch};
    return r->h > 0;
}

/* The window rectangle the view's layout is shown in. */
static SDL_FRect dest_rect(const View *v) {
    int cw, ch, ww, wh;
    content_size(v, &cw, &ch);
    SDL_Rect a = output_area(v->ren);
    ww = a.w, wh = a.h;
    int integer = SETTING(SET_FILTER) == FILTER_PIXEL && !view_shader(v);
    float pixel = pixel_width(v);
    if (view_layout(v) == LAYOUT_PORTRAIT) { /* at the top: the pad below */
        SDL_FRect r = fit_portrait((float)ww / pixel, (float)wh, integer);
        return (SDL_FRect){SDL_floorf(r.x * pixel) + a.x, r.y + a.y, r.w * pixel, r.h};
    }
    float h = SDL_min((float)wh, (float)ww * ch / (cw * pixel));
    if (integer && h >= ch) {
        h = SDL_floorf(h / ch) * ch; /* integer scaling */
    }
    float w = h * cw / ch * pixel;
    return (SDL_FRect){a.x + SDL_floorf((ww - w) / 2), a.y + SDL_floorf((wh - h) / 2), w, h};
}

/* The window clear of a phone's camera; in Portrait a screen's place alone. */
static SDL_Rect screen_area(int screen);
/* A page for each screen in the main window: Portrait's menus, and the title demo in every layout with both. */
static int both_here(void) {
    int x, y;
    return view_layout(&primary) == LAYOUT_PORTRAIT || (attract_running() && screen_slot(&primary, 0, &x, &y) && screen_slot(&primary, 1, &x, &y));
}
static SDL_Rect modern_area(int screen) {
    int x, y;
    return both_here() && screen_slot(&primary, screen, &x, &y) ? screen_area(screen) : output_area(primary.ren);
}
/* A screen's place in the main window, empty where it is not shown there. */
static SDL_Rect screen_area(int screen) {
    int cw, ch, x, y;
    if (!screen_slot(&primary, screen, &x, &y)) return (SDL_Rect){0, 0, 0, 0};
    content_size(&primary, &cw, &ch);
    SDL_FRect d = dest_rect(&primary);
    float kx = d.w / (float)cw, ky = d.h / (float)ch;
    return (SDL_Rect){(int)SDL_roundf(d.x + (float)x * kx), (int)SDL_roundf(d.y + (float)y * ky), (int)SDL_roundf(SCREEN_W * kx), (int)SDL_roundf(SCREEN_H * ky)};
}

/* Internal resolution: N times the layout's native size. */
static int internal_scale(const View *v, const SDL_FRect *dest) {
    if (SETTING(SET_RESOLUTION)) return SETTING(SET_RESOLUTION);
    int cw, ch;
    content_size(v, &cw, &ch);
    return SDL_clamp((int)SDL_ceilf(dest->h / ch * pixel_width(v)), 1, RES_MAX);
}

static void resize_window(void) {
    int cw, ch;
    content_size(&primary, &cw, &ch);
    if (!(SDL_GetWindowFlags(primary.win) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED))) {
        if (main_shown(&primary)) cw = cw * SCREEN_H / ch, ch = SCREEN_H; /* the same window zoomed out */
        SDL_SetWindowSize(primary.win, (int)SDL_lroundf((float)(cw * WINDOW_SCALE) * pixel_width(&primary)), ch * WINDOW_SCALE);
    }
}

static SDL_AtomicInt portrait_on; /* display_portrait */
static SDL_AtomicInt both_shown;  /* display_both_shown */
static int reupload_second; /* the second display's picture sent again (it came, or a setting changed) */
static void apply_orientation(void);

static void submit_second(const uint32_t *bottom);

/* Display thread, each frame: a second display that came or went (Android): the main window shows the top screen alone
 * meanwhile, both screens as the DS has them, landscape; then the Layout setting again. 1 while one is on. */
static int second_display_follow(void) {
    static int was, was_tv, was_top;
    int now = second_display_on(), tv = second_display_tv(), top = top_away(); /* TV mode: the Layout on the TV, as without */
    if (now != was || tv != was_tv || top != was_top) {
        was = now, was_tv = tv, was_top = top;
        second_display_tv_bottom(top);
        ss_set_enabled(!now && !top); /* both screens shown, as a DS: DS game mode, no pad */
        apply_orientation();
        reupload = reupload_second = 1;
        rt_log("second display: %s", now ? "on" : top ? "top screen" : "off");
    }
    return now || top;
}

/* The app upright for Portrait, else landscape (either way up); logs the layout the main window shows. */
static void apply_orientation(void) {
    int l = view_layout(&primary), portrait = l == LAYOUT_PORTRAIT;
    static int logged = -1;
    if (l != logged) rt_log("layout: %s", layout_names[l]), logged = l;
    SDL_SetAtomicInt(&portrait_on, portrait);
    SDL_SetHint(SDL_HINT_ORIENTATIONS, portrait ? "Portrait PortraitUpsideDown" : "LandscapeLeft LandscapeRight");
    android_set_portrait(portrait);
}

static void apply_window_mode(SDL_Window *win, int mode) {
#ifdef __ANDROID__
    mode = WINDOW_BORDERLESS; /* phones: always the whole screen, the system bars hidden (the row is not listed) */
#endif
    if (mode == WINDOW_WINDOWED) {
        SDL_SetWindowFullscreen(win, false);
        return;
    }
    if (mode == WINDOW_FULLSCREEN) {
        SDL_DisplayID d = SDL_GetDisplayForWindow(win);
        const SDL_DisplayMode *desk = SDL_GetDesktopDisplayMode(d);
        SDL_DisplayMode m;
        if (desk && SDL_GetClosestFullscreenDisplayMode(d, desk->w, desk->h, desk->refresh_rate, true, &m)) {
            SDL_SetWindowFullscreenMode(win, &m);
        }
    } else {
        SDL_SetWindowFullscreenMode(win, NULL); /* borderless, at the desktop's mode */
    }
    SDL_SetWindowFullscreen(win, true);
}

/* The second window follows Window mode on a monitor of its own; on the main window's, it stays windowed. */
static void apply_second_mode(void) {
    if (!secondary.win) return;
    int mode = force_windowed ? WINDOW_WINDOWED : SETTING(SET_WINDOW);
    if (SDL_GetDisplayForWindow(secondary.win) == SDL_GetDisplayForWindow(primary.win)) mode = WINDOW_WINDOWED;
    apply_window_mode(secondary.win, mode);
}

/* ---- filters ---- */

/* Scale2x (EPX): each pixel becomes 2x2, taking a neighbour's colour along edges between two equal neighbours. */
void display_scale2x(const uint32_t *src, int w, int h, uint32_t *dst) {
    for (int y = 0; y < h; y++) {
        const uint32_t *up = src + (y > 0 ? y - 1 : y) * w, *row = src + y * w, *down = src + (y < h - 1 ? y + 1 : y) * w;
        uint32_t *d0 = dst + (2 * y) * (2 * w), *d1 = d0 + 2 * w;
        for (int x = 0; x < w; x++) {
            uint32_t p = row[x], a = up[x], d = down[x];
            uint32_t c = row[x > 0 ? x - 1 : x], b = row[x < w - 1 ? x + 1 : x];
            int edge = a != d && c != b;
            d0[2 * x] = edge && c == a ? a : p;
            d0[2 * x + 1] = edge && a == b ? b : p;
            d1[2 * x] = edge && c == d ? c : p;
            d1[2 * x + 1] = edge && d == b ? d : p;
        }
    }
}

static int screen_width(int tex) { return tex == 6 ? bui_w : tex >= 2 ? main_w : SCREEN_W; }
static int ui_tall(void) { return !SETTING(SET_ZOOM_UI); } /* the UI layer as tall as the picture (video_set_ui_edges) */
static int screen_height(int tex) { return tex == 6 ? bui_h : tex >= 2 && (tex < 5 || ui_tall()) ? main_h : SCREEN_H; }

int display_smooth(void) { return !SETTING(SET_SHADER) && SETTING(SET_FILTER) == FILTER_SMOOTH; }

const uint8_t *display_color_curve(void) {
    int v = SETTING(SET_COLOR);
    if (!v) return NULL;
    if (gamma_lut_for != v) {
        for (int i = 0; i < 256; i++) gamma_lut[i] = (uint8_t)SDL_lroundf(255 * SDL_powf(i / 255.0f, color_exponents[v]));
        gamma_lut_for = v;
    }
    return gamma_lut;
}

/* px with the Color setting applied (px itself for Original). */
static const uint32_t *color_corrected(const uint32_t *px, int w, int h) {
    if (!display_color_curve()) return px;
    for (int i = 0; i < w * h; i++) {
        uint32_t c = px[i];
        corrected[i] = (c & 0xFF000000u) | (uint32_t)gamma_lut[(c >> 16) & 0xFF] << 16 |
                       (uint32_t)gamma_lut[(c >> 8) & 0xFF] << 8 | gamma_lut[c & 0xFF];
    }
    return corrected;
}

/* ---- minimap ---- */

/* The setting can apply to the view: it shows the main screen of single screen mode. */
static int minimap_allowed(const View *v) { return v == &primary && ss_enabled() && main_shown(v); }

#define MINIMAP_MARGIN 4

static float minimap_scale(void) { return minimap_scales[SETTING(SET_MINIMAP_SIZE)]; }

/* Its top left corner, in rows of the DS screen (192 over the picture's height): the picture's own, clear of the touch pad. */
static SDL_FPoint minimap_at(const View *v) {
    SDL_FPoint at = {MINIMAP_MARGIN, MINIMAP_MARGIN};
    if (!vpad_over_picture()) return at;
    SDL_FRect d = dest_rect(v);
    float k = d.h / SCREEN_H, kx = k * pixel_width(v);
    if (k <= 0) return at;
    SDL_FRect box = {d.x + at.x * kx, d.y + at.y * k, SS_MAP_W * minimap_scale() * kx, SS_MAP_H * minimap_scale() * k};
    vpad_clear(&box, MINIMAP_MARGIN * k, d.x + d.w / 2, d.y + d.h);
    return (SDL_FPoint){(box.x - d.x) / kx, (box.y - d.y) / k};
}

/* A text box stays uncovered: the map's last row must be above its first. */
static int minimap_shown(const View *v) {
    return SETTING(SET_MINIMAP) && minimap_allowed(v) && !sysmenu_is_open() && !attract_running() &&
           ss_minimap_rows() >= (int)SDL_ceilf(minimap_at(v).y + SS_MAP_H * minimap_scale());
}

/* The map alone is asked for: the renderer tells which pixels are the parchment. */
static int minimap_cut(void) {
    return SETTING(SET_MINIMAP) && SETTING(SET_MINIMAP_BG) != MINIMAP_BG_PARCHMENT && minimap_allowed(&primary);
}

#define MINIMAP_SHADOW_ALPHA 0.55f
#define MINIMAP_SHADOW_MARGIN 6    /* around the map's pixels, in the panel's pixels */
#define MINIMAP_SHADOW_RADIUS 8.0f /* the corners' radius, in the panel's pixels */
static SDL_Rect minimap_box; /* Minimap background Shadow: where its square goes on the panel */

/* The map panel of the bottom screen, with the Color setting, its rounded corners (black beside it) transparent;
 * with Minimap background Off or Shadow, its parchment too. Made again when the map or a setting changes. */
static void upload_minimap(void) {
    if (!minimap_tex) {
        minimap_tex = SDL_CreateTexture(primary.ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, SS_MAP_W, SS_MAP_H);
        if (!minimap_tex) return;
        SDL_SetTextureBlendMode(minimap_tex, SDL_BLENDMODE_BLEND);
    }
    const VideoBottomTop *map = video_bottom_top();
    struct { uint32_t serial; int cut, color; } now = {map->serial, minimap_cut(), SETTING(SET_COLOR)};
    static struct { uint32_t serial; int cut, color; } sent;
    if (!memcmp(&now, &sent, sizeof now)) return;
    memcpy(&sent, &now, sizeof now);
    static uint32_t px[SS_MAP_W * SS_MAP_H];
    const uint32_t *in = color_corrected(map->rgba[SS_MAP_Y], SCREEN_W, SS_MAP_H);
    for (int y = 0; y < SS_MAP_H; y++) {
        const uint32_t *src = &in[y * SCREEN_W + SS_MAP_X];
        uint32_t *dst = &px[y * SS_MAP_W];
        int x0 = 0, x1 = SS_MAP_W;
        while (x0 < x1 && src[x0] == 0xFF000000u) x0++;
        while (x1 > x0 && src[x1 - 1] == 0xFF000000u) x1--;
        for (int x = 0; x < SS_MAP_W; x++) dst[x] = x >= x0 && x < x1 ? src[x] : 0;
    }
    static uint8_t keep[SS_MAP_W * SS_MAP_H];
    static uint32_t cut_serial;
    static int cut;
    if (now.cut && cut_serial != map->map_serial) cut_serial = map->map_serial, cut = minimap_cutout(map, keep);
    for (int i = 0; now.cut && cut && i < SS_MAP_W * SS_MAP_H; i++)
        if (!keep[i] && map->layer[SS_MAP_Y + i / SS_MAP_W][SS_MAP_X + i % SS_MAP_W] != 4 /* a sprite */) px[i] = 0;
    int x0 = SS_MAP_W, y0 = SS_MAP_H, x1 = -1, y1 = -1; /* the map's pixels, and a margin */
    for (int y = 0; y < SS_MAP_H; y++) {
        for (int x = 0; x < SS_MAP_W; x++) {
            if (!px[y * SS_MAP_W + x]) continue;
            x0 = SDL_min(x0, x), x1 = SDL_max(x1, x), y0 = SDL_min(y0, y), y1 = SDL_max(y1, y);
        }
    }
    if (x1 < 0) {
        minimap_box = (SDL_Rect){0};
    } else {
        x0 = SDL_max(x0 - MINIMAP_SHADOW_MARGIN, 0), y0 = SDL_max(y0 - MINIMAP_SHADOW_MARGIN, 0);
        x1 = SDL_min(x1 + MINIMAP_SHADOW_MARGIN, SS_MAP_W - 1), y1 = SDL_min(y1 + MINIMAP_SHADOW_MARGIN, SS_MAP_H - 1);
        minimap_box = (SDL_Rect){x0, y0, x1 - x0 + 1, y1 - y0 + 1};
    }
    SDL_UpdateTexture(minimap_tex, NULL, px, SS_MAP_W * 4);
}

/* Minimap background Shadow: a black square of w x h with rounded corners (radius r), translucent, its edges
 * smoothed over a pixel; made again when its size changes. */
static SDL_Texture *minimap_shadow(SDL_Renderer *ren, int w, int h, float r) {
    static SDL_Texture *tex;
    static int tw, th;
    if (tex && tw == w && th == h) return tex;
    SDL_DestroyTexture(tex);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    uint32_t *px = tex ? SDL_malloc((size_t)w * h * 4) : NULL;
    if (!px) {
        SDL_DestroyTexture(tex);
        return tex = NULL;
    }
    tw = w, th = h;
    r = SDL_min(r, SDL_min(w, h) / 2.0f);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            /* distance outside the square shrunk by r, at the pixel's centre */
            float dx = SDL_max(r - (x + 0.5f), (x + 0.5f) - (w - r)), dy = SDL_max(r - (y + 0.5f), (y + 0.5f) - (h - r));
            dx = SDL_max(dx, 0), dy = SDL_max(dy, 0);
            float cover = SDL_clamp(r + 0.5f - SDL_sqrtf(dx * dx + dy * dy), 0.0f, 1.0f);
            px[y * w + x] = (uint32_t)SDL_lroundf(255 * MINIMAP_SHADOW_ALPHA * cover) << 24;
        }
    }
    SDL_UpdateTexture(tex, NULL, px, w * 4);
    SDL_free(px);
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    return tex;
}

/* Into the internal target (n x native), at `at` (minimap_at). Nearest at a whole multiple of the panel's pixels;
 * otherwise nearest would drop or double some of them. */
static void draw_minimap(SDL_Renderer *ren, float n, SDL_FPoint at) {
    if (!minimap_tex) return;
    float k = minimap_scale() * n;
    at.x = SDL_roundf(at.x * n), at.y = SDL_roundf(at.y * n);
    int w = (int)SDL_roundf(SS_MAP_W * k), h = (int)SDL_roundf(SS_MAP_H * k);
    const SDL_Rect *b = &minimap_box;
    if (SETTING(SET_MINIMAP_BG) == MINIMAP_BG_SHADOW && b->w > 0) {
        float bx = SDL_roundf(b->x * k), by = SDL_roundf(b->y * k);
        int bw = (int)SDL_roundf((b->x + b->w) * k - bx), bh = (int)SDL_roundf((b->y + b->h) * k - by);
        SDL_Texture *shadow = minimap_shadow(ren, bw, bh, MINIMAP_SHADOW_RADIUS * k);
        if (shadow) SDL_RenderTexture(ren, shadow, NULL, &(SDL_FRect){at.x + bx, at.y + by, (float)bw, (float)bh});
    }
    SDL_SetTextureScaleMode(minimap_tex, k >= 1 && k == SDL_floorf(k) ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
    SDL_RenderTexture(ren, minimap_tex, NULL, &(SDL_FRect){at.x, at.y, (float)w, (float)h});
}

/* ---- HD graphics mods ---- */

static inline uint32_t rgb555(uint16_t c) {
    uint32_t r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    return (r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16;
}

/* A texel of the HD art, weighted and with the added colour, as the renderer composed the native pixel; through
 * the Color setting's curve (lut, NULL for Original). */
static inline uint32_t hd_mix(uint32_t c, int weight, uint32_t add, const uint8_t *lut) {
    uint32_t out = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) {
        uint32_t v = (((c >> s) & 0xFF) * (uint32_t)weight >> 4) + ((add >> s) & 0xFF);
        v = v > 255 ? 255 : v;
        out |= (uint32_t)(lut ? lut[v] : v) << s;
    }
    return out;
}

/* Rows y0..y1-1, columns x0..x1-1 of a screen (w columns) drawn at k times its size into out, which holds the
 * rectangle from column x0, row top (job of compose_hd). Pixels without HD art are transparent (0: the texture is
 * premultiplied, so its linear filtering fades the HD art's edges into what is under it), but those beside HD art: their
 * own colour (px), so stretched past its 4x (TrueType letters at a larger view), the art's edge fades into that and not
 * into its own background's colour (a box around each letter on the menus' stone moved from elsewhere). */
/* over: the world map's clouds (the still layer over the picture): each pixel's share is its
 * alpha in px, the HD art weighted by it (premultiplied) and clear where its texels are. */
typedef struct HdJob { const VideoHd *src; const uint32_t *px; const uint16_t *palette; const uint8_t *lut; uint32_t *out; int w, h, k, x0, x1, top, y0, y1, over; } HdJob;

/* Premultiplied by alpha a (0-255). */
static inline uint32_t premultiplied(uint32_t c, uint32_t a) {
    uint32_t out = a << 24;
    for (int s = 0; s < 24; s += 8) out |= (((c >> s) & 0xFF) * a / 255) << s;
    return out;
}

static void compose_rows(const HdJob *j) {
    int w = j->w, k = j->k, ow = (j->x1 - j->x0) * k;
    uint8_t at[SCALE_MAX + 1][RES_MAX]; /* by HD scale: the HD texel under each of a pixel's k columns */
    for (int es = 1; es <= SCALE_MAX; es++) for (int sx = 0; sx < k; sx++) at[es][sx] = (uint8_t)(sx * es / k);
    for (int y = j->y0; y < j->y1; y++) {
        for (int x = j->x0; x < j->x1; x++) {
            const VideoHd *r = &j->src[y * w + x];
            const GfxHdTile *t = r->tile ? gfxmod_tile(r->tile >> 8) : NULL;
            uint32_t *o = j->out + (size_t)(y - j->top) * k * ow + (size_t)(x - j->x0) * k;
            if (!t) {
                int beside = (x > 0 && r[-1].tile) || (x + 1 < w && r[1].tile) || (y > 0 && r[-w].tile) ||
                             (y + 1 < j->h && r[w].tile);
                uint32_t c = beside ? j->px[y * w + x] : 0; /* 0 where it is clear (the party layer around its sprites) */
                if (c) c = j->over ? 0 : c | 0xFF000000u; /* the clouds: their own pixels show there (upload) */
                for (int sy = 0; sy < k; sy++) for (int sx = 0; sx < k; sx++) o[sy * ow + sx] = c;
                continue;
            }
            int es = t->scale, n = 8 * es, tx = (r->tile >> 5) & 7, ty = (r->tile >> 2) & 7;
            int hflip = (r->tile >> 1) & 1, vflip = r->tile & 1;
            uint32_t add = rgb555(r->added), below = 0xFF000000u | rgb555(r->below), share = j->px[y * w + x] >> 24;
            if (j->lut) below = hd_mix(below, 16, 0, j->lut);
            if (j->over) below = 0;
            const uint16_t *pal = r->pal & VIDEO_HD_OWN ? j->palette + 1024 + (r->pal & 15) * 16 : j->palette + ((r->pal >> 4) & 1) * 0x200 + ((r->pal >> 5) & 1) * 0x100 +
                                  (t->bpp8 ? 0 : (r->pal & 15) * 16);
            const uint8_t *col = at[es];
            for (int sy = 0; sy < k; sy++) {
                int v = ty * es + (vflip ? es - 1 - col[sy] : col[sy]);
                uint32_t *line = o + sy * ow;
                if (t->indexed) {
                    const uint8_t *texels = (const uint8_t *)t->px + v * n + tx * es;
                    for (int sx = 0; sx < k; sx++) {
                        uint8_t i = texels[hflip ? es - 1 - col[sx] : col[sx]];
                        line[sx] = !i ? below : j->over ? premultiplied(hd_mix(rgb555(pal[i]), 16, 0, j->lut), share)
                                                        : hd_mix(rgb555(pal[i]), r->weight, add, j->lut);
                    }
                } else {
                    const uint32_t *texels = (const uint32_t *)t->px + v * n + tx * es;
                    for (int sx = 0; sx < k; sx++) {
                        uint32_t a = texels[hflip ? es - 1 - col[sx] : col[sx]];
                        line[sx] = !(a >> 24) ? below : j->over ? premultiplied(hd_mix(a, 16, 0, j->lut), share * (a >> 24) / 255)
                                                               : hd_mix(a, r->weight, add, j->lut);
                    }
                }
            }
        }
    }
}

/* compose_rows over the job's rectangle, in bands on worker threads (up to HD_WORKERS, leaving the game's and this
 * thread's cores) and this one. */
#define HD_WORKERS 6
static HdJob hd_jobs[HD_WORKERS + 1];
static SDL_Semaphore *hd_go[HD_WORKERS], *hd_done;
static int hd_workers = -1;

static int SDLCALL hd_worker(void *arg) {
    int i = (int)(intptr_t)arg;
    for (;;) {
        SDL_WaitSemaphore(hd_go[i]);
        compose_rows(&hd_jobs[i]);
        SDL_SignalSemaphore(hd_done);
    }
    return 0;
}

static void compose_hd(const HdJob *job) {
    if (hd_workers < 0) {
        int want = SDL_clamp(SDL_GetNumLogicalCPUCores() - 2, 0, HD_WORKERS);
        hd_done = SDL_CreateSemaphore(0);
        for (hd_workers = 0; hd_done && hd_workers < want; hd_workers++) {
            if (!(hd_go[hd_workers] = SDL_CreateSemaphore(0))) break;
            SDL_Thread *t = SDL_CreateThread(hd_worker, "hd", (void *)(intptr_t)hd_workers);
            if (!t) break;
            SDL_DetachThread(t);
        }
    }
    int bands = hd_workers + 1;
    for (int i = 0; i < bands; i++) {
        hd_jobs[i] = *job;
        int rows = job->y1 - job->y0;
        hd_jobs[i].y0 = job->y0 + rows * i / bands, hd_jobs[i].y1 = job->y0 + rows * (i + 1) / bands;
    }
    for (int i = 0; i < hd_workers; i++) SDL_SignalSemaphore(hd_go[i]);
    compose_rows(&hd_jobs[hd_workers]);
    for (int i = 0; i < hd_workers; i++) SDL_WaitSemaphore(hd_done);
}

/* The screen's sources, when the view draws it from HD art now (not through a shader; Mods on, or the letters of a
 * Steam translation drawn from TrueType). */
static int letters_k; /* the HD scale the main window's letters are drawn at (gfxfont_view_scale) */

static const VideoHd *hd_source(const View *v, int tex) {
    if (!hd_frame || !hd_frame->on || view_shader(v) || (!SETTING(SET_MODS) && !gfxfont_extras() && !button_art_on()) || !gfxmod_hd_scale() ||
        tex == 6) /* the battle UI: pixels only */
        return NULL;
    return tex == 0 ? hd_frame->top : tex == 1 ? hd_frame->bottom : tex == 2 ? hd_frame->main
           : tex == 3 ? hd_frame->party : tex == 4 ? hd_frame->still : hd_frame->ui;
}

/* Draws and uploads the HD art of screen `tex` (through the Color setting's curve) at k times its size,
 * to the view: the part `r` (native pixels) that has it, and what was drawn last time outside it (made transparent
 * again); 0 if it cannot. */
static int upload_hd(View *v, int tex, const VideoHd *src, const uint32_t *px, int k, SDL_Rect r) {
    int w = screen_width(tex), h = screen_height(tex);
    float tw = 0, th = 0;
    SDL_Texture **hd_tex = v->hd_tex;
    if (hd_tex[tex]) SDL_GetTextureSize(hd_tex[tex], &tw, &th);
    int full_w = (tex >= 2 ? VIDEO_LINE_MAX : SCREEN_W) * k, full_h = (tex >= 2 ? VIDEO_ROWS_MAX : SCREEN_H) * k;
    if ((int)tw != full_w || (int)th != full_h) {
        SDL_DestroyTexture(hd_tex[tex]);
        hd_tex[tex] = SDL_CreateTexture(v->ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, full_w, full_h);
        if (!hd_tex[tex]) return 0;
        SDL_SetTextureScaleMode(hd_tex[tex], SDL_SCALEMODE_LINEAR);
        SDL_SetTextureBlendMode(hd_tex[tex], SDL_BLENDMODE_BLEND_PREMULTIPLIED); /* its pixels are opaque or 0 */
        v->hd_rect[tex] = (SDL_Rect){0, 0, full_w / k, full_h / k}; /* all of it, the first time */
    }
    static size_t have;
    size_t need = (size_t)VIDEO_LINE_MAX * VIDEO_ROWS_MAX * k * k;
    if (have < need) {
        SDL_free(hd_px);
        hd_px = SDL_malloc(need * 4);
        have = hd_px ? need : 0;
        if (!hd_px) return 0;
    }
    SDL_Rect at = r, was = v->hd_rect[tex];
    if (was.x + was.w > w || was.y + was.h > h) {
        /* Drawn last in a larger picture than this one: made transparent here, as only this one's pixels are drawn
         * below (a place name of the world map, faded to black, came back beside the next one when a frame between was
         * a smaller picture, #136). */
        SDL_memset4(hd_px, 0, (size_t)was.w * was.h * k * k);
        SDL_UpdateTexture(hd_tex[tex], &(SDL_Rect){was.x * k, was.y * k, was.w * k, was.h * k}, hd_px, was.w * k * 4);
    } else SDL_GetRectUnion(&at, &was, &at);
    v->hd_rect[tex] = r;
    int ow = at.w * k;
    compose_hd(&(HdJob){src, px, hd_frame->palette, SETTING(SET_COLOR) ? gamma_lut : NULL, hd_px, w, h, k, at.x, at.x + at.w,
                        at.y, at.y, at.y + at.h, tex == 4 && still_over});
    SDL_UpdateTexture(hd_tex[tex], &(SDL_Rect){at.x * k, at.y * k, ow, at.h * k}, hd_px, ow * 4);
    return 1;
}

/* The part of a screen (w x h) whose sources have HD art, and a pixel around it (for linear filtering); 0 if none. */
static int hd_part(const VideoHd *src, int w, int h, SDL_Rect *r) {
    int x0 = w, x1 = -1, y0 = -1, y1 = -1;
    for (int y = 0; y < h; y++) {
        const VideoHd *row = &src[y * w];
        int first = 0;
        while (first < w && !row[first].tile) first++;
        if (first == w) continue;
        int last = w - 1;
        while (!row[last].tile) last--;
        x0 = SDL_min(x0, first), x1 = SDL_max(x1, last);
        if (y0 < 0) y0 = y;
        y1 = y;
    }
    if (y0 < 0) return 0;
    x0 = SDL_max(x0 - 1, 0), y0 = SDL_max(y0 - 1, 0), x1 = SDL_min(x1 + 1, w - 1), y1 = SDL_min(y1 + 1, h - 1);
    *r = (SDL_Rect){x0, y0, x1 - x0 + 1, y1 - y0 + 1};
    return 1;
}

/* The world map's clouds over the picture (still layer, over), each pixel's alpha its share (eva * 255 / 16): set
 * so that, blended over the picture under them (main, through the Color setting's curve), they give the screen's own
 * blend (5-bit, rounded down) through the curve, not the blend of the curves at 8 bits (the clouds came out
 * lighter). The picture under a cloud moves by less than a pixel with it, so this holds but for its edges. */
static uint32_t clouds_px[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];
static const uint32_t *clouds_corrected(const uint32_t *px, const uint32_t *under, int w, int h) {
    static uint8_t same[256];
    const uint8_t *lut = same;
    if (display_color_curve()) lut = display_color_curve();
    else for (int i = 0; i < 256; i++) same[i] = (uint8_t)i;
    for (int i = 0; i < w * h; i++) {
        uint32_t c = px[i], u = under[i], a = c >> 24, out = c & 0xFF000000u;
        int eva = (int)(a * 16 + 127) / 255;
        for (int sh = 0; sh < 24 && a; sh += 8) {
            int c5 = (c >> (sh + 3)) & 31, u5 = (u >> (sh + 3)) & 31, b5 = SDL_min((c5 * eva + u5 * (16 - eva)) >> 4, 31);
            int want = lut[b5 << 3 | b5 >> 2], low = lut[(u >> sh) & 0xFF] * (255 - (int)a);
            int v = (want * 255 - low + (int)a / 2) / (int)a;
            out |= (uint32_t)SDL_clamp(v, 0, 255) << sh;
        }
        clouds_px[i] = a ? out : 0;
    }
    return clouds_px;
}

/* Uploads screen `tex` to the view; shown: the screen is in its layout (only those are drawn from HD art). */
static void upload(View *v, int tex, const uint32_t *px, int shown) {
    int w = screen_width(tex), h = screen_height(tex);
    if (!(tex == 4 && still_over)) px = color_corrected(px, w, h); /* the clouds: clouds_corrected */
    const VideoHd *src = shown ? hd_source(v, tex) : NULL;
    SDL_FRect dest = dest_rect(v);
    int k = src ? SDL_min(gfxmod_hd_scale(), internal_scale(v, &dest)) : 0;
    if (k && v == &primary) gfxfont_view_scale(k), letters_k = k; /* letters are drawn for the main window's scale */
    SDL_Rect part; /* only where it has HD art: that is drawn over the screen */
    v->hd_k[tex] = k > 1 && hd_part(src, w, h, &part) && upload_hd(v, tex, src, px, k, part) ? k : 0;
    /* The clouds are translucent: drawn from HD art or
     * pixels, not both. */
    if (v->hd_k[tex] && tex == 4 && still_over) {
        static uint32_t clear[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];
        for (int i = 0; i < w * h; i++) clear[i] = src[i].tile ? 0 : px[i];
        px = clear;
    }
    SDL_UpdateTexture(v->native[tex], &(SDL_Rect){0, 0, w, h}, px, w * 4);
    if (SETTING(SET_FILTER) == FILTER_SMOOTH) {
        display_scale2x(px, w, h, scale2x_tmp);
        display_scale2x(scale2x_tmp, w * 2, h * 2, scaled);
        SDL_UpdateTexture(v->smooth[tex], &(SDL_Rect){0, 0, w * SMOOTH_SCALE, h * SMOOTH_SCALE}, scaled,
                          w * SMOOTH_SCALE * 4);
    }
}

/* A picture of the game's in a texture of its own, for a modern page: with the Color setting and the Smooth filter.
 * Its colours are as they show (0 where there is none). */
void display_picture(SDL_Renderer *ren, SDL_Texture **t, const uint32_t *px, int w, int h) {
    int smooth = display_smooth(), k = smooth ? SMOOTH_SCALE : 1;
    float tw = 0, th = 0;
    px = color_corrected(px, w, h);
    if (smooth) display_scale2x(px, w, h, scale2x_tmp), display_scale2x(scale2x_tmp, w * 2, h * 2, scaled), px = scaled;
    if (*t) SDL_GetTextureSize(*t, &tw, &th);
    if ((int)tw != w * k || (int)th != h * k) {
        SDL_DestroyTexture(*t);
        *t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w * k, h * k);
        if (!*t) return;
        SDL_SetTextureBlendMode(*t, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        SDL_SetTextureScaleMode(*t, smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_PIXELART);
    }
    SDL_UpdateTexture(*t, NULL, px, w * k * 4);
}

/* LCD (DS) filter: the DS screen's pixel grid, after Gigaherz's lcd3x shader (public domain): within each
 * screen pixel, a row factor (scanlines between rows) times a column factor per color channel (the red, green
 * and blue subpixel stripes), (brighten + sin(2 pi t + phase)) / (brighten + 1) with lcd3x's defaults. The
 * factors depend only on the place within the pixel, so they are one pixel's worth (n x n at internal scale n),
 * tiled over each screen and multiplied in (SDL_BLENDMODE_MOD): what the shader computes, on any renderer. */
#define LCD_BRIGHTEN_SCANLINES 16.0f
#define LCD_BRIGHTEN_STRIPES 4.0f

static SDL_Texture *lcd_grid(View *v, int n) {
    if (v->lcd_mask && v->lcd_mask_n == n) return v->lcd_mask;
    SDL_DestroyTexture(v->lcd_mask);
    SDL_Texture *lcd_mask = v->lcd_mask = SDL_CreateTexture(v->ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, n, n);
    v->lcd_mask_n = n;
    if (!lcd_mask) return NULL;
    static const float phase[3] = {SDL_PI_F / 2, SDL_PI_F / 2 - 2 * SDL_PI_F / 3, SDL_PI_F / 2 - 4 * SDL_PI_F / 3};
    uint32_t *px = SDL_malloc((size_t)n * n * 4);
    if (!px) return NULL;
    for (int j = 0; j < n; j++) {
        float row = (LCD_BRIGHTEN_SCANLINES + SDL_sinf(2 * SDL_PI_F * (j + 0.5f) / n)) / (LCD_BRIGHTEN_SCANLINES + 1);
        for (int i = 0; i < n; i++) {
            uint32_t c = 0xFF000000u;
            for (int ch = 0; ch < 3; ch++) {
                float f = row * (LCD_BRIGHTEN_STRIPES + SDL_sinf(2 * SDL_PI_F * (i + 0.5f) / n + phase[ch])) /
                          (LCD_BRIGHTEN_STRIPES + 1);
                c |= (uint32_t)SDL_lroundf(255 * f) << (8 * ch); /* ABGR8888: red in the low byte */
            }
            px[j * n + i] = c;
        }
    }
    SDL_UpdateTexture(lcd_mask, NULL, px, n * 4);
    SDL_free(px);
    SDL_SetTextureBlendMode(lcd_mask, SDL_BLENDMODE_MOD);
    SDL_SetTextureScaleMode(lcd_mask, SDL_SCALEMODE_NEAREST);
    return lcd_mask;
}

/* *t as a w x h render target of ren, made again when its size differs. */
static SDL_Texture *sized_target(SDL_Renderer *ren, SDL_Texture **t, int w, int h) {
    float tw = 0, th = 0;
    if (*t) SDL_GetTextureSize(*t, &tw, &th);
    if ((int)tw != w || (int)th != h) {
        SDL_DestroyTexture(*t);
        *t = w > 0 && h > 0 ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h) : NULL;
        if (*t) SDL_SetTextureScaleMode(*t, SDL_SCALEMODE_NEAREST);
        if (*t) SDL_SetTextureBlendMode(*t, SDL_BLENDMODE_NONE); /* copied as they are (shaders may leave alpha 0) */
    }
    return *t;
}

/* The shown screens through the shader, each from its place in the internal target (native size) to its place
 * in the window. 0 if the shader cannot run: nothing is drawn. */
static int draw_shaded(const SDL_FRect *shown, const int *screens, int nshown, int cw, int ch, const SDL_FRect *dest) {
    SDL_Renderer *ren = primary.ren;
    float kx = dest->w / cw, ky = dest->h / ch;
    SDL_FRect at[2];
    for (int i = 0; i < nshown; i++) {
        const SDL_FRect *r = &shown[i];
        at[i] = (SDL_FRect){SDL_roundf(dest->x + r->x * kx), SDL_roundf(dest->y + r->y * ky), SDL_roundf(r->w * kx),
                            SDL_roundf(r->h * ky)};
        int s = screens[i];
        if (!sized_target(ren, &shader_in[s], (int)r->w, (int)r->h) ||
            !sized_target(ren, &shader_out[s], (int)at[i].w, (int)at[i].h)) {
            return 0;
        }
        SDL_SetRenderTarget(ren, shader_in[s]);
        SDL_RenderTexture(ren, primary.internal, r, NULL);
        SDL_SetRenderTarget(ren, NULL);
        if (!shader_run(s, SETTING(SET_SHADER) - 1, shader_in[s], shader_out[s], shader_frames)) return 0;
    }
    for (int i = 0; i < nshown; i++) SDL_RenderTexture(ren, shader_out[screens[i]], NULL, &at[i]);
    shader_frames++;
    return 1;
}

/* Draws part s (native pixels) of screen `tex` at d: the screen, then its HD art over it. */
static void draw_tex(const View *v, int tex, SDL_FRect s, SDL_FRect d) {
    int k = !view_shader(v) && SETTING(SET_FILTER) == FILTER_SMOOTH ? SMOOTH_SCALE : 1, hk = v->hd_k[tex];
    SDL_RenderTexture(v->ren, k > 1 ? v->smooth[tex] : v->native[tex], &(SDL_FRect){s.x * k, s.y * k, s.w * k, s.h * k}, &d);
    if (hk) SDL_RenderTexture(v->ren, v->hd_tex[tex], &(SDL_FRect){s.x * hk, s.y * hk, s.w * hk, s.h * hk}, &d);
}

/* Zoomed out, the UI layer over the main screen (at x, y, cw x ch native pixels), not slid with camera smoothing.
 * Smaller: at the picture's scale, on the screen's own 192 rows in its middle (on the picture's pixels, so its text
 * scales as evenly). Original size: at the scale and in the place it has when not zoomed out, its 192 rows over the
 * whole height (between the picture's pixels: the text scales less evenly, the more so at 77%). */
static void draw_ui(const View *v, int x, int y, int n, int cw, int ch) {
    if (!ui_on) return;
    if (SETTING(SET_ZOOM_UI)) {
        float columns = (float)cw * SCREEN_H / ch;
        draw_tex(v, 5, (SDL_FRect){((float)main_w - columns) / 2, 0, columns, (float)SCREEN_H},
                 (SDL_FRect){(float)x * n, (float)y * n, (float)cw * n, (float)ch * n});
        return;
    }
    if (ui_tall()) { /* the picture's rows, its boxes at the view's top and bottom (video.c ui_to_edges) */
        draw_tex(v, 5, (SDL_FRect){(float)main_guard, (float)main_guard_rows, (float)cw, (float)ch},
                 (SDL_FRect){(float)x * n, (float)y * n, (float)cw * n, (float)ch * n});
        return;
    }
    float top = (float)(ch - SCREEN_H) / 2;
    draw_tex(v, 5, (SDL_FRect){(float)main_guard, 0, (float)cw, (float)SCREEN_H},
             (SDL_FRect){(float)x * n, ((float)y + top) * n, (float)cw * n, (float)SCREEN_H * n});
}

/* The battle UI over the main screen's shown part (at x, y, cw x ch native pixels), not slid. */
static void draw_battle_ui(const View *v, int x, int y, int n, int cw, int ch) {
    if (!bui_on || v != &primary) return;
    draw_tex(v, 6, (SDL_FRect){0, 0, (float)bui_w, (float)bui_h}, (SDL_FRect){(float)x * n, (float)y * n, (float)cw * n, (float)ch * n});
}

static int touch_on; /* this frame has the modern bottom screen (draw_touch) */
static int demo_on;  /* this frame is the title demo's, with a page in place of the bottom screen (draw_cover) */
static int movie_on; /* a cutscene plays with the modern menus on: nothing of the DS's beside it */

/* Draws the view's shown screens into its internal target, then the target into its window (through the shader
 * if one is chosen: then the target is the native size). */
static void draw_screens(View *v) {
    SDL_Renderer *ren = v->ren;
    int cw, ch;
    content_size(v, &cw, &ch);
    SDL_FRect dest = dest_rect(v);
    int shader = view_shader(v);
    int n = shader ? 1 : internal_scale(v, &dest);
    SDL_Texture *internal = sized_target(ren, &v->internal, cw * n, ch * n);
    if (!internal) return;
    SDL_SetRenderTarget(ren, internal);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_FRect shown[2];
    int screens[2], nshown = 0;
    for (int screen = 0; screen < 2; screen++) {
        int x, y;
        if (!screen_slot(v, screen, &x, &y) || (screen && (touch_on || demo_on || movie_on))) continue;
        int tex = screen == 0 && main_shown(v) ? 2 : screen; /* the main screen alone */
        if (tex != 2 || !main_guard) {
            int w = screen_width(tex), h = screen_height(tex);
            SDL_FRect r = {(float)x * n, (float)y * n, (float)w * n, (float)h * n};
            draw_tex(v, tex, (SDL_FRect){0, 0, (float)w, (float)h}, r);
            screens[nshown] = screen;
            shown[nshown++] = r;
            if (tex == 2) draw_ui(v, x, y, n, cw, ch), draw_battle_ui(v, x, y, n, cw, ch);
            continue;
        }
        /* The field with its hidden columns and rows, slid (camera smoothing); rows beyond the picture repeat its edge. */
        float vw = (float)(main_w - 2 * main_guard), sx = (float)main_guard + slide_x, vh = (float)ch, gy = (float)main_guard_rows;
        float hidden = SDL_clamp(slide_y, -gy, gy), o = slide_y - hidden; /* the slide from the hidden rows, and beyond them */
        screens[nshown] = screen;
        shown[nshown++] = (SDL_FRect){(float)x * n, (float)y * n, vw * n, vh * n};
        if (still_on && !still_over && !still_slid) { /* what holds still on screen (the prison bridge's sky): under the slid picture, not slid */
            draw_tex(v, 4, (SDL_FRect){(float)main_guard, gy, vw, vh}, (SDL_FRect){(float)x * n, (float)y * n, vw * n, vh * n});
        }
        float rows = vh - SDL_fabsf(o), top = o < 0 ? -o : 0;
        for (int tex = still_slid ? 4 : 2; tex >= 2; tex -= 2) { /* Zeal's clouds, between their whole pixels, then the picture over them */
            float tx = tex == 4 ? sx - still_x : sx;
            draw_tex(v, tex, (SDL_FRect){tx, gy + hidden + (o > 0 ? o : 0), vw, rows}, (SDL_FRect){(float)x * n, (top + y) * n, vw * n, rows * n});
            if (o != 0) {
                float edge = o > 0 ? main_h - 1 : 0, at = o > 0 ? rows : 0;
                draw_tex(v, tex, (SDL_FRect){tx, edge, vw, 1}, (SDL_FRect){(float)x * n, (at + y) * n, vw * n, SDL_fabsf(o) * n});
            }
        }
        if (party_on) { /* the sprites the camera follows: not slid (drawn at the main screen's scale) */
            draw_tex(v, 3, (SDL_FRect){(float)main_guard, gy, vw, vh}, (SDL_FRect){(float)x * n, (float)y * n, vw * n, vh * n});
        }
        if (still_over) { /* the world map's clouds, over the party too: slid with the picture, and on between their whole pixels */
            float cx = sx - still_x, cy = gy + hidden - still_y;
            draw_tex(v, 4, (SDL_FRect){cx, cy, vw, vh}, (SDL_FRect){(float)x * n, (float)y * n, vw * n, vh * n});
        }
        draw_ui(v, x, y, n, cw, ch);
        draw_battle_ui(v, x, y, n, cw, ch);
    }
    if (minimap_shown(v)) draw_minimap(ren, (float)n * (main_shown(v) ? (float)ch / SCREEN_H : 1), minimap_at(v));
    SDL_Texture *grid = !shader && SETTING(SET_FILTER) == FILTER_LCD ? lcd_grid(v, n) : NULL;
    int dialog = nshown && !screens[0] && mm_dialog_shown(); /* over the field's screen, under what a filter does to it */
    if (dialog && (shader || grid)) mm_dialog_draw(ren, &(SDL_Rect){(int)shown[0].x, (int)shown[0].y, (int)shown[0].w, (int)shown[0].h}), dialog = 0;
    for (int i = 0; grid && i < nshown; i++) SDL_RenderTextureTiled(ren, grid, NULL, 1, &shown[i]);
    SDL_SetRenderTarget(ren, NULL);
    if (!shader || !draw_shaded(shown, screens, nshown, cw, ch, &dest)) {
        SDL_SetTextureScaleMode(internal, SETTING(SET_FILTER) == FILTER_PIXEL ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
        SDL_RenderTexture(ren, internal, NULL, &dest);
    }
    if (dialog) { /* straight to the window, sharper */
        float kx = dest.w / (float)(cw * n), ky = dest.h / (float)(ch * n);
        mm_dialog_draw(ren, &(SDL_Rect){(int)SDL_roundf(dest.x + shown[0].x * kx), (int)SDL_roundf(dest.y + shown[0].y * ky),
                                        (int)SDL_roundf(shown[0].w * kx), (int)SDL_roundf(shown[0].h * ky)});
    }
    SDL_FRect m;
    if (tm_on && v == &primary && menu_rect(v, &m)) /* System Settings by touch: over everything, the window wide */
        draw_tex(v, 6, (SDL_FRect){0, 0, (float)bui_w, (float)bui_h}, m);
}

/* The modern menus, through what the Graphics filter does to the screens: LCD draws them at a whole number of pixels to a
 * unit, with its grid, and scales that to the window; a shader gets them two pixels to a unit: at one, those that take
 * more than 200 rows for interlaced (crt-geom) leave out every other row of the letters. Smooth
 * is in their pictures (mm_draw.c), and the others are their own drawing, straight to the window. */
static float modern_k = 1; /* the pixels they are drawn in, to one of the window */
typedef void ModernDraw(SDL_Renderer *, const SDL_Rect *);
static void draw_modern(SDL_Renderer *ren, const SDL_Rect *area, ModernDraw *draw) {
    SDL_Texture *out = SDL_GetRenderTarget(ren);
    int shader = view_shader(&primary), lcd = !shader && SETTING(SET_FILTER) == FILTER_LCD;
    float unit = area->h > 0 ? mmd_unit((float)area->w, (float)area->h, draw != mm_dialog_draw && draw != mm_cover_draw && draw != mm_touch_draw && !attract_shown()) : 0;
    modern_k = 1;
    if ((shader || lcd) && unit > 0) {
        int n = shader ? 2 : SDL_clamp((int)SDL_ceilf(unit - 0.01f), 1, RES_MAX);
        SDL_Rect all = {0, 0, (int)SDL_lroundf((float)area->w / unit * (float)n), (int)SDL_lroundf((float)area->h / unit * (float)n)};
        SDL_Texture *in = sized_target(ren, &primary.internal, all.w, all.h), *grid = lcd ? lcd_grid(&primary, n) : NULL;
        if (in) {
            SDL_FRect at = {(float)area->x, (float)area->y, (float)area->w, (float)area->h};
            modern_k = (float)all.w / (float)area->w;
            SDL_SetRenderTarget(ren, in);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);
            draw(ren, &all);
            if (grid) SDL_RenderTextureTiled(ren, grid, NULL, 1, NULL);
            SDL_SetRenderTarget(ren, NULL);
            if (shader && sized_target(ren, &shader_out[0], area->w, area->h) && shader_run(0, SETTING(SET_SHADER) - 1, in, shader_out[0], shader_frames++))
                in = shader_out[0];
            else SDL_SetTextureScaleMode(in, SDL_SCALEMODE_LINEAR);
            if (out) SDL_SetRenderTarget(ren, out);
            SDL_RenderTexture(ren, in, NULL, &at);
            return;
        }
    }
    draw(ren, area);
}

/* Where both screens are shown (Portrait, a second display or window), the modern menus are on the bottom one, the touch
 * screen, and the other has their backdrop, still, with the menu's name (mm_cover_draw). That is drawn once into `cover`
 * and again only when something in it changes. A touch screen that is not in SDL's window (menu_away) gets its menu
 * drawn into `away` and read back, 60 times a second at most: Android's has a GPU context of its own (second_display.c),
 * and the letters and pictures of the menus are textures of the window's renderer. */
enum { AWAY_W = 480, AWAY_H = 360, /* a page's units */
#ifdef __ANDROID__
       AWAY_MAX = 2
#else
       AWAY_MAX = 3
#endif
};
static SDL_Texture *cover, *away, *sent; /* sent: the second window's, of its own renderer */
static int menu_split(void) { return both_here() || screen_elsewhere(); }
/* System Settings alone may be on the other one instead, and its cover here; the title demo always is. */
static int menu_moved(void) { return attract_running() || (SETTING(SET_MENU_SCREEN) && mm_covers() && !sysmenu_asking_load()); }
static int menu_away(void) { return menu_split() && screen_elsewhere() && view_swapped(&primary) == menu_moved(); }
enum { SENT_NONE, SENT_COVER, SENT_TOUCH };
static int sent_is; /* what the other window or display has, but for a menu */

/* What was drawn into a target, to the other window or display. */
static void send_target(SDL_Renderer *ren, SDL_Texture *t) {
    SDL_SetRenderTarget(ren, t);
    SDL_Surface *s = SDL_RenderReadPixels(ren, NULL);
    SDL_SetRenderTarget(ren, NULL);
    if (s && (s->format != SDL_PIXELFORMAT_ABGR8888 || s->pitch != s->w * 4)) {
        SDL_Surface *same = SDL_ConvertSurface(s, SDL_PIXELFORMAT_ABGR8888);
        SDL_DestroySurface(s), s = same;
    }
    if (!s) return;
    if (!secondary.win) second_display_submit(s->pixels, s->w, s->h, 1, NULL, 0, (SDL_Rect){0, 0, 0, 0}, 0);
    else {
        if (sent && (sent->w != s->w || sent->h != s->h)) SDL_DestroyTexture(sent), sent = NULL;
        if (!sent && (sent = SDL_CreateTexture(secondary.ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, s->w, s->h))) SDL_SetTextureBlendMode(sent, SDL_BLENDMODE_NONE);
        if (sent) SDL_UpdateTexture(sent, NULL, s->pixels, s->pitch);
    }
    SDL_DestroySurface(s);
}

/* A picture for it, 4:3 as it is shown there. */
static SDL_Rect sent_area(void) {
    int w = 0, h = 0;
    if (secondary.win) SDL_GetRenderOutputSize(secondary.ren, &w, &h);
    else second_display_size(&w, &h);
    int n = SDL_clamp((SDL_min(h, w * 3 / 4) + AWAY_H - 1) / AWAY_H, 1, AWAY_MAX);
    return (SDL_Rect){0, 0, AWAY_W * n, AWAY_H * n};
}

/* What the pictures kept below look like: the settings, and `of`. */
static uint32_t looks_key(uint32_t of, SDL_Rect at) {
    static const int looks[] = {SET_FILTER, SET_COLOR, SET_SHADER, SET_FONT_BIG, SET_MODS, SET_LANGUAGE, SET_UI_OPACITY};
    uint32_t key[2 + SDL_arraysize(looks)] = {of, (uint32_t)(at.w << 16 ^ at.h)};
    for (size_t i = 0; i < SDL_arraysize(looks); i++) key[2 + i] = (uint32_t)SETTING(looks[i]);
    return SDL_crc32(1, key, sizeof key);
}

/* A picture kept in t and drawn again only when it changed, at its place in the window or (there) sent to the other one. */
static void draw_kept(SDL_Renderer *ren, SDL_Texture **t, SDL_Rect at, int there, int changed, ModernDraw *draw) {
    int w = !there && draw == mm_touch_draw ? (int)SDL_lroundf((float)at.w / pixel_width(&primary)) : at.w; /* that page is 4:3 (Pixel shape) */
    int made = changed || !*t || (*t)->w != w || (*t)->h != at.h || (there && (sent_is != there || reupload_second));
    if (!sized_target(ren, t, w, at.h)) return;
    if (w != at.w) SDL_SetTextureScaleMode(*t, SDL_SCALEMODE_LINEAR);
    if (made) {
        SDL_SetRenderTarget(ren, *t);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        MmStage menus = mmd; /* the finger is still on the menu's */
        float k = modern_k;
        mmd_other(1); /* its scale is another: the menu's pictures are not to be made again for it */
        draw_modern(ren, &(SDL_Rect){0, 0, w, at.h}, draw);
        mmd_other(0);
        mmd = menus, modern_k = k;
        SDL_SetRenderTarget(ren, NULL);
        if (there) send_target(ren, *t), sent_is = there, reupload_second = 0;
    }
    if (!there) SDL_RenderTexture(ren, *t, NULL, &(SDL_FRect){(float)at.x, (float)at.y, (float)at.w, (float)at.h});
}

static void draw_cover(SDL_Renderer *ren) {
    static uint32_t was;
    int there = screen_elsewhere() && !menu_away();
    SDL_Rect at = !there ? modern_area(menu_moved()) : secondary.win ? output_area(secondary.ren) : sent_area();
    if (at.w <= 0 || at.h <= 0) return;
    uint32_t is = looks_key(mm_cover_key(), at);
    draw_kept(ren, &cover, at, there ? SENT_COVER : SENT_NONE, is != was, mm_cover_draw);
    was = is;
}

/* The bottom screen in play (mm_touch.c). */
/* A cutscene is on the main screen, wherever that is: sent there if it is the second window's. */
static int movie_away(void) { return secondary.win && view_swapped(&primary) && movie_running(); }
static int draw_movie(SDL_Renderer *ren) {
    static SDL_Texture *whole;
    static int was;
    int away = movie_away();
    SDL_Rect at = away ? output_area(secondary.ren) : view_layout(&primary) == LAYOUT_PORTRAIT ? screen_area(0) : output_area(ren);
    if (!away) return was = 0, movie_draw(ren, &at);
    if (!sized_target(ren, &whole, at.w, at.h)) return 0;
    SDL_SetRenderTarget(ren, whole);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    int plays = movie_draw(ren, &at);
    SDL_SetRenderTarget(ren, NULL);
    if (plays == 2 || (plays && !was)) send_target(ren, whole), sent_is = SENT_NONE;
    return was = plays;
}

static int touch_away(void) { return screen_elsewhere() && !view_swapped(&primary); } /* not in SDL's window */
static void draw_touch(SDL_Renderer *ren, int new_frame) {
    static SDL_Texture *page;
    static uint32_t was;
    int there = touch_away(), changed = new_frame && mm_touch_changed(&video_bottom_top()->rgba[0][0]);
    SDL_Rect at = there ? sent_area() : screen_area(1);
    if (at.w <= 0 || at.h <= 0) return;
    uint32_t is = looks_key(0, at);
    draw_kept(ren, &page, at, there ? SENT_TOUCH : SENT_NONE, changed || is != was, mm_touch_draw);
    was = is;
}

/* A menu, with its cover (covered) or over the game's other screen. */
static void draw_menu(SDL_Renderer *ren, ModernDraw *draw, int covered) {
    if (covered && menu_split()) draw_cover(ren);
    if (!menu_away()) {
        SDL_Rect area = modern_area(menu_split() && !menu_moved());
        if (covered || menu_split()) draw_modern(ren, &area, draw);
        else modern_k = 1, draw(ren, &area);
        return;
    }
    static Uint64 last;
    Uint64 now = SDL_GetTicks();
    if (now - last < 15 && away) return;
    last = now;
    SDL_Rect all = sent_area();
    if (!sized_target(ren, &away, all.w, all.h)) return;
    SDL_SetRenderTarget(ren, away);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    draw_modern(ren, &all, draw);
    send_target(ren, away), sent_is = SENT_NONE;
}

void display_top_part(SDL_Renderer *ren, const SDL_FRect *from, const SDL_FRect *to, int lit) {
    static SDL_Texture *whole; /* at a whole number of pixels to one of its own */
    int n = SDL_clamp((int)SDL_ceilf(to->w / from->w - 0.01f), 1, RES_MAX);
    SDL_Texture *target = SDL_GetRenderTarget(ren), *in = sized_target(ren, &whole, (int)from->w * n, (int)from->h * n);
    if (!in) return;
    SDL_SetRenderTarget(ren, in);
    draw_tex(&primary, 0, *from, (SDL_FRect){0, 0, from->w * (float)n, from->h * (float)n});
    SDL_SetRenderTarget(ren, target);
    if (!lit) SDL_SetTextureBlendMode(in, SDL_BLENDMODE_NONE);
    else if (!SDL_SetTextureBlendMode(in, SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_MAXIMUM, SDL_BLENDFACTOR_ONE,
                                                                     SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_MAXIMUM)))
        SDL_SetTextureBlendMode(in, SDL_BLENDMODE_ADD); /* not every renderer has the other */
    SDL_SetTextureScaleMode(in, SETTING(SET_FILTER) == FILTER_PIXEL ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
    SDL_RenderTexture(ren, in, NULL, to);
}

/* ---- interface ---- */

/* The Shader setting's choices: Off, then the shaders shader_init kept; the saved one chosen if listed. */
static void list_shaders(void) {
    int n = shader_count();
    shader_names = SDL_calloc((size_t)n + 1, sizeof *shader_names);
    if (!shader_names) return;
    shader_names[0] = off_names[0];
    for (int i = 0; i < n; i++) shader_names[i + 1] = shader_key(i);
    int v = lookup(shader_names, n + 1, saved_shader);
    settings[SET_SHADER] = (Setting){"shader", "Shader", n + 1, v > 0 ? v : 0, shader_names, NULL};
}

/* The Translation language setting's choices: the Steam copy's translations, the saved one chosen if listed (else
 * English). */
static void list_steam_languages(void) {
    int n = se_language_count();
    if (!n || steam_lang_names) return;
    steam_lang_names = SDL_calloc((size_t)n, sizeof *steam_lang_names);
    if (!steam_lang_names) return;
    for (int i = 0; i < n; i++) steam_lang_names[i] = se_language(i);
    int v = lookup(steam_lang_names, n, saved_steam_lang);
    if (v < 0) v = SDL_max(lookup(steam_lang_names, n, "en"), 0);
    settings[SET_STEAM_LANG] = (Setting){"steamlang", "Translation language", n, v, steam_lang_names, NULL};
}

/* Connect Steam version's folder picker (Android: the activity's, SDL has none there): the folder chosen, handed to
 * the main thread (the dialog may answer on a thread of its own). */
static SDL_Mutex *pick_lock;
static char picked[1024];
static int pick_done, pick_open;
static void SDLCALL steam_folder_chosen(void *data, const char *const *list, int filter) {
    (void)data, (void)filter;
    SDL_LockMutex(pick_lock);
    picked[0] = 0;
    if (list && list[0]) snprintf(picked, sizeof picked, "%s", list[0]);
    pick_done = 1;
    SDL_UnlockMutex(pick_lock);
}

void display_steam_pick(void) {
    if (pick_open || (!pick_lock && !(pick_lock = SDL_CreateMutex()))) return;
    pick_open = 1;
#ifdef __ANDROID__
    android_pick_folder();
#else
    SDL_ShowOpenFolderDialog(steam_folder_chosen, NULL, primary.win, steam_path[0] ? steam_path : NULL, false);
#endif
}

int display_steam_picked(int *ok) {
    if (!pick_lock) return 0;
    char dir[sizeof picked];
#ifdef __ANDROID__
    char uri[sizeof picked];
    if (pick_open && android_picked_folder(uri, sizeof uri)) steam_folder_chosen(NULL, (const char *const[]){uri, NULL}, 0);
#endif
    SDL_LockMutex(pick_lock);
    int done = pick_done;
    snprintf(dir, sizeof dir, "%s", picked);
    pick_done = 0;
    SDL_UnlockMutex(pick_lock);
    if (!done) return 0;
    pick_open = 0;
    if (!dir[0]) return 0; /* cancelled */
    *ok = se_connect(dir);
    if (*ok) {
        if (SETTING(SET_STEAM)) se_cache_maps();
        snprintf(steam_path, sizeof steam_path, "%s", dir);
        list_steam_languages();
        save_settings();
        sp_start();
    }
    return 1;
}

/* The view's screen textures (the first count of top, bottom, main, party, still, UI, battle UI). The main screen is opaque
 * except where the still layer shows through it; the party, still and UI layers are transparent elsewhere. */
static int create_textures(View *v, int count) {
    for (int i = 0; i < count; i++) {
        int w = i >= 2 ? VIDEO_LINE_MAX : SCREEN_W, h = i >= 2 ? VIDEO_ROWS_MAX : SCREEN_H;
        v->native[i] = SDL_CreateTexture(v->ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        v->smooth[i] = SDL_CreateTexture(v->ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING,
                                         w * SMOOTH_SCALE, h * SMOOTH_SCALE);
        if (!v->native[i] || !v->smooth[i]) return 0;
        SDL_SetTextureScaleMode(v->native[i], SDL_SCALEMODE_NEAREST);
        SDL_SetTextureScaleMode(v->smooth[i], SDL_SCALEMODE_LINEAR);
    }
    for (int i = 2; i < count; i++) {
        SDL_SetTextureBlendMode(v->native[i], SDL_BLENDMODE_BLEND);
        SDL_SetTextureBlendMode(v->smooth[i], SDL_BLENDMODE_BLEND);
    }
    return 1;
}

/* ---- second screen window ---- */

/* r is mostly on a monitor (a saved place whose monitor is gone is not). */
static int on_a_display(const SDL_Rect *r) {
    SDL_Rect b, in;
    SDL_DisplayID d = SDL_GetDisplayForRect(r);
    return d && SDL_GetDisplayUsableBounds(d, &b) && SDL_GetRectIntersection(r, &b, &in) && in.w * 2 >= r->w &&
           in.h * 2 >= r->h;
}

/* First time: centred on a monitor other than the main window's; with none, beside the main window where it
 * fits. */
static void default_second_place(SDL_Rect *r) {
    SDL_DisplayID mine = SDL_GetDisplayForWindow(primary.win), other = 0;
    int n = 0;
    SDL_DisplayID *ds = SDL_GetDisplays(&n);
    for (int i = 0; ds && i < n && !other; i++) {
        if (ds[i] != mine) other = ds[i];
    }
    SDL_free(ds);
    SDL_Rect b;
    if (!SDL_GetDisplayUsableBounds(other ? other : mine, &b)) b = (SDL_Rect){0, 0, 1280, 720};
    r->w = SDL_min(SCREEN_W * WINDOW_SCALE, b.w);
    r->h = SDL_min(SCREEN_H * WINDOW_SCALE, b.h);
    r->x = b.x + (b.w - r->w) / 2;
    r->y = b.y + (b.h - r->h) / 2;
    int mx, my, mw, mh;
    if (other || !SDL_GetWindowPosition(primary.win, &mx, &my) || !SDL_GetWindowSize(primary.win, &mw, &mh)) return;
    if (mx + mw + r->w <= b.x + b.w) r->x = mx + mw;
    else if (mx - r->w >= b.x) r->x = mx - r->w;
    r->y = SDL_clamp(my, b.y, b.y + b.h - r->h);
}

/* Keeps the second window's place, while it is a plain window. */
static void remember_second_place(void) {
    if (!secondary.win ||
        (SDL_GetWindowFlags(secondary.win) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED))) {
        return;
    }
    SDL_Rect r;
    if (SDL_GetWindowPosition(secondary.win, &r.x, &r.y) && SDL_GetWindowSize(secondary.win, &r.w, &r.h)) second_rect = r;
}

static void close_second(void) {
    remember_second_place();
    SDL_DestroyRenderer(secondary.ren); /* and its textures */
    SDL_DestroyWindow(secondary.win);
    secondary = (View){0}, sent = NULL;
    SDL_ResetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS);
    ss_set_enabled(1);
}

/* Opens the second window where it was last (or default_second_place), in Window mode on a monitor of its own.
 * 0 if it cannot. */
static int open_second(void) {
    /* Exclusive fullscreen would otherwise minimize the main window whenever the other one takes the focus. */
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    SDL_Rect r = second_rect;
    if (!r.w || !on_a_display(&r)) default_second_place(&r);
    secondary.win = SDL_CreateWindow("Egg of Time - Second screen", r.w, r.h,
                                     SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
    if (!secondary.win || !(secondary.ren = SDL_CreateRenderer(secondary.win, NULL)) || !create_textures(&secondary, 3)) { /* the main one too: swapped, it is there */
        fprintf(stderr, "Second screen window: %s\n", SDL_GetError());
        close_second();
        return 0;
    }
    SDL_SetWindowPosition(secondary.win, r.x, r.y);
    SDL_ShowWindow(secondary.win);
    apply_second_mode();
    ss_set_enabled(0); /* both DS screens as they are, not laid out for one */
    return 1;
}

void display_event(const SDL_Event *e) {
    if (e->type < SDL_EVENT_WINDOW_FIRST || e->type > SDL_EVENT_WINDOW_LAST || !secondary.win) return;
    int second = e->window.windowID == SDL_GetWindowID(secondary.win);
    switch (e->type) {
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        if (second) {
            display_setting_set(SET_SECOND, 0);
        } else { /* SDL quits by itself only when the last window closes */
            SDL_PushEvent(&(SDL_Event){.type = SDL_EVENT_QUIT});
        }
        break;
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED: apply_second_mode(); break;
    case SDL_EVENT_WINDOW_MOVED:
    case SDL_EVENT_WINDOW_RESIZED:
        if (second) second_moved = SDL_GetTicks();
        break;
    }
}

void display_save_settings(void) { save_settings(); }

void display_reload_settings(void) {
    snprintf(ini_path, sizeof ini_path, "%seggoftime.ini", rt_data_dir());
    load_settings();
    if (!se_available()) se_init(steam_path), list_steam_languages(); /* this folder's Steam copy */
    if (SETTING(SET_STEAM)) se_cache_maps();
}

int display_init(void) {
    snprintf(ini_path, sizeof ini_path, "%seggoftime.ini", rt_data_dir());
    load_settings();
#ifdef __ANDROID__
    /* First start on a phone: its screen's highest rate, for camera smoothing where it has 90 Hz or more, else 60 (a
     * frame presented as it comes, no more than the game's). */
    if (!framerate_read) {
        int hz = android_max_refresh(), fps = hz >= 143 ? 144 : hz >= 119 ? 120 : hz >= 89 ? 90 : 60;
        for (int i = 0; i < settings[SET_FRAMERATE].count; i++)
            if (fps_values[i] == fps) SETTING(SET_FRAMERATE) = i;
        rt_log("display: screen up to %d Hz, framerate %d", hz, fps);
    }
#endif
    se_init(steam_path); /* the Steam copy: the menu lists its settings */
    if (SETTING(SET_STEAM)) se_cache_maps();
    list_steam_languages();
    shader_scan();
    force_windowed = SDL_getenv("EGG_WINDOWED") != NULL;
    int cw, ch;
    content_size(&primary, &cw, &ch);
    cw *= WINDOW_SCALE, ch *= WINDOW_SCALE;
    if (force_windowed) SDL_sscanf(SDL_getenv("EGG_WINDOWED"), "%dx%d", &cw, &ch); /* a test's: "1560x720" */
    SDL_Window *win = primary.win = SDL_CreateWindow("Egg of Time", cw, ch,
                           SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE | (shader_count() ? SDL_WINDOW_OPENGL : 0));
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 0;
    }
#if !defined(_WIN32) && !defined(__ANDROID__)
    /* Windows takes the icon from res/icon.rc; elsewhere the executable carries none. */
    SDL_Surface *icon = SDL_LoadPNG_IO(SDL_IOFromConstMem(icon_png, sizeof icon_png), true);
    if (icon) {
        SDL_SetWindowIcon(win, icon);
        SDL_DestroySurface(icon);
    }
#endif
    /* Shaders run on the OpenGL renderer; without them (or OpenGL 3.3), SDL's default renderer. */
    SDL_Renderer *ren = shader_count() ? SDL_CreateRenderer(win, "opengl") : NULL;
    if (ren && !shader_init(ren)) {
        SDL_DestroyRenderer(ren);
        ren = NULL;
    }
    if (!ren && !(ren = SDL_CreateRenderer(win, NULL))) {
        fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
        return 0;
    }
    primary.ren = ren;
    list_shaders();
    SDL_SetRenderVSync(ren, SETTING(SET_VSYNC));
    if (SETTING(SET_WINDOW) != WINDOW_WINDOWED) last_full = SETTING(SET_WINDOW);
    if (!force_windowed) apply_window_mode(win, SETTING(SET_WINDOW));
    log_settings();
    log_renderer(win, ren);
    if (!create_textures(&primary, 7)) return 0;
#ifndef __ANDROID__ /* Android: the activity's second display, told once the game's loop runs (main.c) */
    if (SETTING(SET_SECOND)) {
        if (!open_second()) SETTING(SET_SECOND) = 0;
        resize_window();
    }
#endif
    apply_orientation();
    return 1;
}

/* The battle UI for this frame, from the bottom screen (in a DS-mode battle on one screen). */
static void battle_ui_frame(const uint32_t *bottom) {
    int cw, ch, lx, ly;
    SDL_FRect m;
    bui_on = tm_on = 0;
    if (sysmenu_is_open() && layer_rect(&primary, &lx, &ly, &cw, &ch) && menu_rect(&primary, &m)) {
        /* System Settings by touch, on the same layer: the battle UI's rows, as wide as the window */
        battle_ui_size(cw, ch, SETTING(SET_ZOOM_UI), &bui_w, &bui_h);
        bui_w = SDL_clamp((int)SDL_lroundf((float)bui_h * m.w / m.h), bui_w, VIDEO_LINE_MAX);
        static int logged_w, logged_h; /* tests: where its points are (EGG_TOUCH_POS "b<x>,<y>") */
        if (bui_w != logged_w || bui_h != logged_h) rt_log("menu layer: %d x %d", bui_w, bui_h), logged_w = bui_w, logged_h = bui_h;
        tm_on = bui_w <= VIDEO_LINE_MAX && bui_h <= VIDEO_ROWS_MAX && tmenu_compose(bui_px, bui_w, bui_h);
        if (tm_on) upload(&primary, 6, bui_px, 1);
        return;
    }
    if (!ss_battle_ui_wanted() || !main_shown(&primary)) return;
    content_size(&primary, &cw, &ch);
    battle_ui_size(cw, ch, SETTING(SET_ZOOM_UI), &bui_w, &bui_h); /* Original size: as when not zoomed out */
    if (bui_w > VIDEO_LINE_MAX || bui_h > VIDEO_ROWS_MAX) return;
    static int logged_w, logged_h; /* tests: where its points are (EGG_TOUCH_POS "b<x>,<y>") */
    if (bui_w != logged_w || bui_h != logged_h) rt_log("battle UI: %d x %d", bui_w, bui_h), logged_w = bui_w, logged_h = bui_h;
    battle_ui_set_acting(battle_list_acting());
    battle_ui_set_auto(auto_battle_on());
    bui_n = battle_ui_compose(bui_px, bui_w, bui_h, bottom, battle_list_frame(bottom), bui_hits, (int)SDL_arraysize(bui_hits),
                              &bui_state);
    bui_on = bui_n > 0;
    bui_bottom = bottom;
    if (bui_on) upload(&primary, 6, bui_px, 1);
}

/* The bottom screen to the second display as the main window would show it: the Color setting applied, Smooth's
 * enlarged copy, HD art and letters (at the main window's letter scale), the LCD grid. Display thread, while
 * hd_frame is the frame's; the work only while a second display is on. */
static void submit_second(const uint32_t *bottom) {
    static uint32_t *hd_out;
    static size_t hd_have;
    int filter = SETTING(SET_FILTER), w = SCREEN_W, h = SCREEN_H;
    const uint32_t *px = color_corrected(bottom, w, h), *base = px;
    if (filter == FILTER_SMOOTH) { /* as the main window's smooth texture */
        display_scale2x(px, w, h, scale2x_tmp);
        display_scale2x(scale2x_tmp, w * 2, h * 2, scaled);
        base = scaled, w *= SMOOTH_SCALE, h *= SMOOTH_SCALE;
    }
    const VideoHd *src = hd_frame && hd_frame->on && (SETTING(SET_MODS) || gfxfont_extras() || button_art_on()) && gfxmod_hd_scale() ? hd_frame->bottom : NULL;
    int k = src ? SDL_min(gfxmod_hd_scale(), SDL_max(letters_k, 1)) : 0;
    SDL_Rect part = {0, 0, 0, 0};
    const uint32_t *hd = NULL;
    if (k > 1 && hd_part(src, SCREEN_W, SCREEN_H, &part)) {
        size_t need = (size_t)part.w * k * part.h * k;
        if (hd_have < need) SDL_free(hd_out), hd_out = SDL_malloc(need * 4), hd_have = hd_out ? need : 0;
        if (hd_out) {
            compose_hd(&(HdJob){src, px, hd_frame->palette, SETTING(SET_COLOR) ? gamma_lut : NULL, hd_out, SCREEN_W, SCREEN_H, k,
                                part.x, part.x + part.w, part.y, part.y, part.y + part.h, 0});
            hd = hd_out;
        }
    }
    /* Sharp and LCD: the Internal resolution, Auto for this display's own size (internal_scale) */
    int enlarge = filter == FILTER_PIXEL ? 0 : filter == FILTER_SMOOTH ? 1 : SETTING(SET_RESOLUTION) ? SETTING(SET_RESOLUTION) : SD_AUTO;
    second_display_submit(base, w, h, enlarge, hd, k, part, filter == FILTER_LCD);
    reupload_second = 0;
}

void display_frame(const uint32_t *const screens[3], const uint32_t *party, const uint32_t *still, const uint32_t *ui,
                   int width, int height, int new_frame, float slide_dx, float slide_dy, const VideoStill *still_at,
                   const VideoHdFrame *hd) {
    /* A main screen of the margin asked for (plus guard) is the field: its guard columns are hidden. */
    main_guard = asked_guard && (width == SCREEN_W + 2 * asked_margin || (asked_zoom_rows && width == SCREEN_W + 2 * asked_zoom_margin)) ? asked_guard : 0;
    main_guard_rows = main_guard && asked_zoom_rows && height == SCREEN_H + 2 * asked_zoom_rows ? VIDEO_SLIDE_ROWS : 0;
    slide_x = main_guard ? slide_dx : 0;
    slide_y = main_guard ? slide_dy : 0;
    asked_guard = camera_smoothing() && wide_view() ? VIDEO_SLIDE_MAX : 0;
    asked_margin = SDL_min(wide_margin() + asked_guard, WIDE_MARGIN_MAX);
    video_set_wide_margin(asked_margin);
    zoom_view(asked_guard, &asked_zoom_rows, &asked_zoom_margin);
    video_set_zoom(asked_zoom_rows, asked_zoom_margin);
    video_set_fill_sides(SETTING(SET_FILL));
    video_set_frameskip(SETTING(SET_FRAMESKIP));
    video_set_steam_edges(SETTING(SET_STEAM));
    video_set_map(SETTING(SET_MINIMAP) && minimap_allowed(&primary) && !attract_running());
    int bottom_seen = 0, sx, sy;
    for (int i = 0; i < 2; i++) bottom_seen |= screen_slot(i ? &secondary : &primary, 1, &sx, &sy);
    bottom_seen |= second_display_follow();
    demo_on = bottom_seen && attract_running(); /* none of the bottom screen is drawn for it */
    video_set_bottom_shown(bottom_seen && !demo_on);
    video_set_camera_smoothing(asked_guard != 0);
    video_set_ui_edges(ui_tall());
    main_w = width;
    main_h = height;
    ui_on = ui != NULL;
    party_on = main_guard && party;
    still_on = main_guard && still;
    int moved = still_on && still_at ? still_at->over : 0;
    still_over = moved == 1, still_slid = moved == 2, still_x = moved ? still_at->x : 0, still_y = moved ? still_at->y : 0;
    int bottom_away = second_display_on() || top_away();
    SDL_SetAtomicInt(&both_shown, view_layout(&primary) == LAYOUT_PORTRAIT || screen_elsewhere());
    movie_on = mm_ours() && movie_running();
    int modern = mm_shown(); /* a modern menu has the window: no screen is composed or uploaded */
    int arena = !modern && mm_arena_battle_shown(); /* its battle takes only the top screen */
    int ages = !modern && mm_ages_shown(); /* it has pictures of its own */
    int asks = !modern && mm_covers(); /* Quick load's question, over the game */
    int menu_there = menu_split() && screen_elsewhere() && (modern || arena || ages || (demo_on && !menu_away()) || (asks && menu_away())); /* the second window or display has a menu or its cover */
    static int menu_was_there;
    if (menu_was_there && !menu_there) reupload = reupload_second = 1;
    menu_was_there = menu_there;
    static int touch_was;
    touch_on = !modern && !arena && !ages && !menu_there && display_touch_page();
    if (touch_was && !touch_on && !demo_on) reupload = reupload_second = 1;
    touch_was = touch_on || demo_on;
    if (!menu_there && !(touch_on && touch_away())) sent_is = SENT_NONE;
    static int arena_was; /* the other pictures are to be sent after it */
    if (ages) arena_was = 1;
    if (arena && (new_frame || reupload || !arena_was)) {
        hd_frame = hd;
        upload(&primary, 0, screens[0], 1);
        hd_frame = NULL;
        reupload = 0, arena_was = 1;
    } else if (!arena && !ages && !modern && (new_frame || reupload || arena_was || (reupload_second && bottom_away))) {
        static const uint32_t nothing[SCREEN_W * SCREEN_H];
        hd_frame = hd;
        if (bottom_away && !menu_there && !touch_on) submit_second(movie_on ? nothing : screens[1]);
        int shown[3] = {0};
        View *at[3] = {&primary, &primary, &primary}; /* the window each screen is uploaded to */
        View *views[2] = {&primary, &secondary};
        for (int i = 0; i < 2; i++) {
            for (int screen = 0, x, y; screen < 2; screen++) {
                if (!screen_slot(views[i], screen, &x, &y)) continue;
                int tex = screen == 0 && main_shown(views[i]) ? 2 : screen;
                shown[tex] = !(screen && (touch_on || demo_on || movie_on));
                at[tex] = views[i];
            }
        }
        for (int i = 0; i < 3; i++) upload(at[i], i, screens[i], shown[i]);
        if (minimap_shown(&primary)) upload_minimap();
        if (party_on) upload(&primary, 3, party, shown[2]);
        if (still_on) upload(&primary, 4, still_over ? clouds_corrected(still, screens[2], width, height) : still, shown[2]);
        if (ui_on) upload(&primary, 5, ui, shown[2]);
        battle_ui_frame(screens[1]);
        hd_frame = NULL;
        reupload = arena_was = 0;
    }
    SDL_Renderer *ren = primary.ren;
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    int movie = draw_movie(ren), movie_there = movie && movie_away(); /* a second display keeps the bottom screen meanwhile, as the DS does ("Touch to start") */
    if (!movie && (modern || arena || ages)) draw_menu(ren, modern ? mm_start_shown() ? mm_start_draw : mm_draw : ages ? mm_ages_draw : mm_arena_battle_draw, 1);
    else if (!movie || (movie_there && !modern && !arena && !ages)) {
        SDL_Rect area = modern_area(0);
        draw_screens(&primary);
        if (touch_on) draw_touch(ren, new_frame);
        if (mm_hint_shown(MM_HINT_BACK) && !asks) draw_modern(ren, &area, mm_hint_draw);
        if (demo_on) draw_cover(ren);
        if (screen_slot(&primary, 0, &sx, &sy)) attract_wipe(ren, &area);
        if (asks && menu_split() && screen_slot(&primary, 0, &sx, &sy)) { /* the game, dimmed as under it on one screen */
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 153);
            SDL_RenderFillRect(ren, &(SDL_FRect){(float)area.x, (float)area.y, (float)area.w, (float)area.h});
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }
        if (asks) draw_menu(ren, mm_draw, 0);
    }
    vpad_phone_frame(); /* TV mode: the pad on the phone (the TV has no touch); else its canvas freed */
    if (!second_display_tv() && !movie) vpad_draw(ren, SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(primary.win)));
    draw_code_hint();
    draw_message();
    draw_popup();
    if (capture_path[0]) {
        SDL_Surface *shot = SDL_RenderReadPixels(ren, NULL);
        if (shot) {
            SDL_SaveBMP(shot, capture_path);
            SDL_DestroySurface(shot);
        }
        capture_path[0] = 0;
    }
    SDL_RenderPresent(ren);
    if (secondary.win) { /* the bottom screen there while a cutscene plays in the main window too */
        SDL_SetRenderDrawColor(secondary.ren, 0, 0, 0, 255);
        SDL_RenderClear(secondary.ren);
        if (movie_there && sent) SDL_RenderTexture(secondary.ren, sent, NULL, NULL);
        else if (menu_there && sent) {
            SDL_FRect at = dest_rect(&secondary);
            SDL_RenderTexture(secondary.ren, sent, NULL, menu_away() ? &at : NULL);
        } else if (touch_on && touch_away() && sent) {
            SDL_FRect at = dest_rect(&secondary);
            SDL_RenderTexture(secondary.ren, sent, NULL, &at);
        } else if (!modern && !arena && !ages) draw_screens(&secondary);
        SDL_RenderPresent(secondary.ren);
    }
    if (second_moved && SDL_GetTicks() - second_moved >= 500) {
        second_moved = 0;
        remember_second_place();
        save_settings();
    }
}

/* No other key held with sc: no modifier, nor any other key. */
static int key_alone(SDL_Scancode sc) {
    int n;
    const bool *down = SDL_GetKeyboardState(&n);
    for (int k = 0; k < n; k++) {
        if (down[k] && k != (int)sc) return 0;
    }
    return 1;
}

int display_key(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_F2:
        if (screen_elsewhere()) {
            show_message("%s", "Layout: one screen per window");
            return 1;
        }
        display_setting_set(SET_LAYOUT, (SETTING(SET_LAYOUT) + 1) % LAYOUT_CHOICES);
        show_message("Layout: %s", layout_labels[SETTING(SET_LAYOUT)]);
        return 1;
    case SDL_SCANCODE_F3:
        swapped = !swapped;
        reupload = 1; /* with the second window, the screens change windows */
        rt_log("setting: swap = %d", swapped);
        show_message("%s", swapped ? "Screens swapped" : "Screens in normal order");
        break;
    case SDL_SCANCODE_F4:
        if (!key_alone(sc)) return 0; /* Alt+F4 closes the window, not changes the filter on the way */
        display_setting_set(SET_FILTER, (SETTING(SET_FILTER) + 1) % settings[SET_FILTER].count);
        show_message("Filter: %s", filter_labels[SETTING(SET_FILTER)]);
        return 1;
    case SDL_SCANCODE_F11:
        display_setting_set(SET_WINDOW, SETTING(SET_WINDOW) == WINDOW_WINDOWED ? last_full : WINDOW_WINDOWED);
        return 1;
    default: return 0;
    }
    save_settings();
    return 1;
}

const char *display_setting_title(int id) { return settings[id].title; }
/* The Language row (SET_LANGUAGE / SET_LANGUAGE_JP) lists the game's languages, then, with a Steam copy connected,
 * its translations: choosing one turns Use Steam translation on in that Translation language. */
static int is_language(int id) { return id == SET_LANGUAGE || id == SET_LANGUAGE_JP; }
static int steam_languages(void) { return se_available() ? se_language_count() : 0; }

int display_setting_count(int id) { return id == SET_LAYOUT ? LAYOUT_CHOICES : settings[id].count + (is_language(id) ? steam_languages() : 0); }
int display_setting_get(int id) {
    if (is_language(id) && *display_steam_text_language()) return settings[id].count + SETTING(SET_STEAM_LANG);
    return settings[id].value;
}
int display_main_only(void) { return main_shown(&primary); }

int display_portrait(void) { return SDL_GetAtomicInt(&portrait_on); }
int display_main_columns(void) { return main_w - 2 * main_guard; }
int display_main_rows(void) { return main_h - 2 * main_guard_rows; }
int display_touch_page(void) { return video_touch_page() && mm_ready() && !attract_shown(); }
int display_both_shown(void) { return SDL_GetAtomicInt(&both_shown); }

int display_second_display(void) { return second_display_on(); }

float display_pad_strip(void) {
    if (!SDL_GetAtomicInt(&portrait_on)) return -1;
    SDL_FRect d = dest_rect(&primary);
    return d.y + d.h;
}
float display_pad_size(void) { return 0.75f /* at 100%, of vpad.c's own unit */ * (0.5f + 0.1f * (float)SETTING(SET_PAD_SIZE)); }
float display_ui_opacity(void) { return 0.5f + 0.05f * (float)SETTING(SET_UI_OPACITY); }
float display_pad_opacity(void) { return 0.1f + 0.1f * (float)SETTING(SET_PAD_OPACITY); }

static float volume(int id) { return (float)(SETTING(SET_VOL_MASTER) * SETTING(id)) / ((VOLUMES - 1) * (VOLUMES - 1)); }
float display_music_volume(void) { return volume(SET_VOL_MUSIC); }
float display_effects_volume(void) { return volume(SET_VOL_EFFECTS); }

int display_setting_shown(int id) {
    switch (id) {
    case SET_LAYOUT: return !screen_elsewhere(); /* one screen per window */
    case SET_MENU_SCREEN: return 0; /* its Toggle button changes it */
#ifdef __ANDROID__
    case SET_DISCORD: return 0; /* no Discord app pipe to reach */
    case SET_WINDOW: return 0; /* always full screen (apply_window_mode) */
    case SET_SECOND: return 1; /* the activity's second display (EggActivity), no window of its own */
#endif
    case SET_LANGUAGE: return !RT_JAPAN;
    case SET_LANGUAGE_JP: return RT_JAPAN;
    case SET_ZOOM_UI: return SETTING(SET_ZOOM) != 0;
    case SET_FILL: return SETTING(SET_ASPECT) != ASPECT_ORIGINAL || SETTING(SET_ZOOM);
#ifndef _WIN32
    case SET_STEAM_ACHIEVEMENTS: return 0; /* through the copy's Windows DLL (steam_presence.c) */
#endif
#ifndef EGG_MEDIA
    case SET_STEAM_MOVIES:
    case SET_STEAM_MUSIC:
    case SET_STEAM_SOUNDS: return 0; /* played by FFmpeg, not in this build */
#endif
    case SET_STEAM:
#ifdef _WIN32
    case SET_STEAM_ACHIEVEMENTS:
#endif
#ifdef EGG_MEDIA
    case SET_STEAM_MOVIES:
    case SET_STEAM_MUSIC:
    case SET_STEAM_SOUNDS:
#endif
    case SET_STEAM_TEXT: return se_available();
    case SET_STEAM_LANG: return se_available() && SETTING(SET_STEAM_TEXT);
    case SET_UI_CLOCK:
    case SET_UI_OPACITY: return SETTING(SET_UI_STYLE) == UI_MODERN;
    case SET_UI_ELEMENTS: return SETTING(SET_UI_STYLE) != UI_DS;
    case SET_UI_ICONS: return SETTING(SET_UI_STYLE) == UI_SNES;
    case SET_MINIMAP: return minimap_allowed(&primary);
    case SET_MINIMAP_SIZE:
    case SET_MINIMAP_BG: return SETTING(SET_MINIMAP) && minimap_allowed(&primary);
    case SET_SHADER: return settings[SET_SHADER].count > 1;
    case SET_FONT_BIG: return SETTING(SET_MODS) && gfxfont_has_ttf(0);
    case SET_FONT_SMALL: return SETTING(SET_MODS) && gfxfont_has_ttf(1);
    case SET_RESOLUTION:
    case SET_FILTER: return !SETTING(SET_SHADER); /* a shader replaces them */
    case SET_PAD_LAYOUT:
    case SET_PAD_SIZE:
    case SET_PAD_OPACITY:
    case SET_PAD_SAVE:
    case SET_PAD_LOAD:
    case SET_PAD_MENU:
    case SET_PAD_FF: return vpad_enabled();
    default: return 1;
    }
}

const char *display_steam_text_language(void) {
    int n = se_available() && SETTING(SET_STEAM_TEXT) ? se_language_count() : 0, v = SETTING(SET_STEAM_LANG);
    return n ? se_language(v >= 0 && v < n ? v : 0) : "";
}

int display_ui_language(void) {
    int l = ui_language_of(display_steam_text_language());
    return l >= 0 ? l : display_language();
}

int display_language(void) {
    if (RT_JAPAN) return SETTING(SET_LANGUAGE_JP) == LANGUAGE_JP_ENGLISH ? LANGUAGE_ID_ENGLISH : LANGUAGE_ID_JAPANESE;
    return SETTING(SET_LANGUAGE) == LANGUAGE_FRENCH ? LANGUAGE_ID_FRENCH : LANGUAGE_ID_ENGLISH;
}

const char *display_shader_path(void) { return SETTING(SET_SHADER) ? settings[SET_SHADER].names[SETTING(SET_SHADER)] : NULL; }

/* A Steam translation's name, by its folder's code: in its own language, as the game's languages are listed. */
static const char *steam_language_label(const char *code) { return ui_language_name(code); }

const char *display_setting_label(int id, int v) {
    if (id == SET_SHADER) return v ? shader_label(v - 1) : "Off";
    if (id == SET_STEAM_LANG) return steam_language_label(settings[id].names[v]);
    if (is_language(id) && v >= settings[id].count) {
        static char buf[64];
        snprintf(buf, sizeof buf, "%s (Steam)", ui_language_name(se_language(v - settings[id].count)));
        return buf;
    }
    if (id == SET_ZOOM && v == 3 && camera_smoothing()) return "80%"; /* the guard rows take 8 of its 248 (zoom_view) */
    if (id != SET_RESOLUTION) return settings[id].labels[v];
    if (v == 0) return "Auto";
    static char buf[32];
    int cw, ch;
    content_size(&primary, &cw, &ch);
    snprintf(buf, sizeof buf, "%dx (%dx%d)", v, cw * v, ch * v);
    return buf;
}

void display_setting_set(int id, int v) {
    rt_log("setting: %s = %s", settings[id].title, display_setting_label(id, v)); /* before it is applied: a crash there shows it */
    if (is_language(id)) {
        settings[SET_STEAM_TEXT].value = v >= settings[id].count;
        if (v >= settings[id].count) {
            /* A Steam translation is served at once over the game running: the game's own language becomes the one
             * it runs in, so no restart is due (a French pick left behind would ask for one). */
            settings[SET_STEAM_LANG].value = v - settings[id].count;
            if (id == SET_LANGUAGE_JP) settings[id].value = rt_language() == LANGUAGE_ID_ENGLISH ? LANGUAGE_JP_ENGLISH : LANGUAGE_JP_JAPANESE;
            else settings[id].value = rt_language() == LANGUAGE_ID_FRENCH ? LANGUAGE_FRENCH : LANGUAGE_ENGLISH;
        } else settings[id].value = v;
        save_settings();
        return;
    }
    settings[id].value = v;
    switch (id) {
    case SET_WINDOW:
        if (v != WINDOW_WINDOWED) last_full = v;
        apply_window_mode(primary.win, v);
        apply_second_mode();
        break;
    case SET_LAYOUT: resize_window(), apply_orientation(); break;
    case SET_SECOND:
#ifdef __ANDROID__
        android_set_second_mode(v);
        break;
#endif
        if (v && !secondary.win && !open_second()) settings[id].value = 0;
        if (!v && secondary.win) close_second();
        resize_window();
        reupload = 1;
        break;
    case SET_STEAM: if (v) se_cache_maps(); break;
    case SET_VSYNC: SDL_SetRenderVSync(primary.ren, v); break;
    case SET_FRAMESKIP: video_set_frameskip(v); break;
    case SET_RESOLUTION: reupload_second = 1; break;
    case SET_FILTER:
    case SET_COLOR: reupload = 1; break;
    }
    save_settings();
}

int display_camera_smoothing(void) { return camera_smoothing(); }

int display_follows_game(void) { return fps_values[SETTING(SET_FRAMERATE)] == 60; }

uint64_t display_frame_ns(void) {
    int fps = fps_values[SETTING(SET_FRAMERATE)];
    return fps ? SDL_NS_PER_SECOND / (uint64_t)fps : 0;
}

int display_screen_point(float wx, float wy, int screen, int *x, int *y) {
    int cw, ch, sx, sy;
    float px, py;
    View *v = secondary.win && SDL_GetMouseFocus() == secondary.win ? &secondary : &primary; /* the pointer's window */
    if (!screen_slot(v, screen, &sx, &sy)) return 0;
    content_size(v, &cw, &ch);
    SDL_RenderCoordinatesFromWindow(v->ren, wx, wy, &px, &py);
    SDL_FRect d = dest_rect(v);
    float cx = (px - d.x) * cw / d.w - sx, cy = (py - d.y) * ch / d.h - sy; /* native pixels in the screen */
    if (screen == 0 && main_shown(v)) { /* a wide main screen: pixels of the 4:3 view in its middle */
        cx -= (float)(cw - SCREEN_W) / 2, cy -= (float)(ch - SCREEN_H) / 2;
    }
    if (cx < 0 || cy < 0 || cx >= SCREEN_W || cy >= SCREEN_H) return 0;
    *x = (int)cx;
    *y = (int)cy;
    return 1;
}

int display_window_point(int screen, int x, int y, float *wx, float *wy) {
    int cw, ch, sx, sy;
    if (!screen_slot(&primary, screen, &sx, &sy)) return 0;
    content_size(&primary, &cw, &ch);
    SDL_FRect d = dest_rect(&primary);
    return SDL_RenderCoordinatesToWindow(primary.ren, d.x + (x + sx + 0.5f) * d.w / cw, d.y + (y + sy + 0.5f) * d.h / ch,
                                         wx, wy);
}

int display_touch(float wx, float wy, int *x, int *y) { return display_screen_point(wx, wy, 1, x, y); }

int display_battle_ui_shown(void) { return bui_on; }

int display_battle_state(void) { return bui_on ? (int)bui_state : BUI_NONE; }

int display_battle_lit_at(int bx, int by) {
    BuiButton b[48];
    int n = bui_on ? battle_ui_buttons(bui_bottom, b, 48) : 0;
    for (int i = 0; i < n; i++)
        if (b[i].lit && bx >= b[i].x && bx < b[i].x + b[i].w && by >= b[i].y && by < b[i].y + b[i].h) return 1;
    return 0;
}

int display_battle_tap(float wx, float wy, int *bx, int *by, int *lit, float *row) {
    int cw, ch, sx, sy;
    float px, py;
    if (!bui_on || !screen_slot(&primary, 0, &sx, &sy)) return BUI_HIT_NONE;
    content_size(&primary, &cw, &ch);
    SDL_RenderCoordinatesFromWindow(primary.ren, wx, wy, &px, &py);
    SDL_FRect d = dest_rect(&primary);
    float cx = (px - d.x) * cw / d.w - sx, cy = (py - d.y) * ch / d.h - sy; /* the main screen's shown pixels */
    int lx = (int)SDL_floorf(cx * bui_w / cw), ly = (int)SDL_floorf(cy * bui_h / ch);
    *row = cy * bui_h / ch;
    for (int i = 0; i < bui_n; i++) {
        const BuiHit *h = &bui_hits[i];
        if (lx < h->x0 || lx >= h->x1 || ly < h->y0 || ly >= h->y1) continue;
        *bx = h->bx, *by = h->by, *lit = h->lit;
        return h->action;
    }
    return BUI_HIT_NONE;
}

void display_hint_point(float wx, float wy, int whole, float *x, float *y) {
    int cw, ch, sx, sy;
    SDL_RenderCoordinatesFromWindow(primary.ren, wx, wy, x, y);
    if (whole || !screen_slot(&primary, 0, &sx, &sy)) {
        SDL_Rect a = output_area(primary.ren);
        *x = (*x - (float)a.x) / (float)a.w, *y = (*y - (float)a.y) / (float)a.h;
        return;
    }
    content_size(&primary, &cw, &ch);
    SDL_FRect d = dest_rect(&primary);
    int wide = main_shown(&primary); /* alone, all of the content */
    *x = ((*x - d.x) * (float)cw / d.w - (float)sx) / (float)(wide ? cw : SCREEN_W);
    *y = ((*y - d.y) * (float)ch / d.h - (float)sy) / (float)(wide ? ch : SCREEN_H);
}

void display_picture_point(float wx, float wy, float *x, float *y) {
    SDL_FRect d = dest_rect(&primary);
    SDL_RenderCoordinatesFromWindow(primary.ren, wx, wy, x, y);
    *x = (*x - d.x) / d.w, *y = (*y - d.y) / d.h;
}

int display_modern_finger(float wx, float wy, int down, float *x, float *y) {
    if (menu_away()) {
        int bx, by, w = away ? away->w : 0;
        if (!secondary.win) down = second_display_touch(&bx, &by);
        else down = down && SDL_GetMouseFocus() == secondary.win && display_touch(wx, wy, &bx, &by);
        if (!down) return 0;
        if (!secondary.win) vpad_touched_away();
        float k = (float)w * modern_k / SCREEN_W;
        *x = ((float)bx + 0.5f) * k, *y = ((float)by + 0.5f) * k;
        return 1;
    }
    SDL_Rect a = modern_area(menu_split() && !menu_moved());
    SDL_RenderCoordinatesFromWindow(primary.ren, wx, wy, x, y);
    *x = (*x - (float)a.x) * modern_k, *y = (*y - (float)a.y) * modern_k;
    return down && !(secondary.win && SDL_GetMouseFocus() == secondary.win); /* there: the cover */
}

int display_cover_finger(float wx, float wy, int down, float *x, float *y) {
    int bx, by, on_second = secondary.win && SDL_GetMouseFocus() == secondary.win;
    if (!menu_split()) return 0;
    if (screen_elsewhere() && !menu_away()) {
        if (!secondary.win) {
            if (!second_display_touch(&bx, &by)) return 0;
            *x = ((float)bx + 0.5f) / SCREEN_W, *y = ((float)by + 0.5f) / SCREEN_H;
            return 1;
        }
        SDL_Rect a = output_area(secondary.ren);
        SDL_RenderCoordinatesFromWindow(secondary.ren, wx, wy, x, y);
        *x /= (float)a.w, *y /= (float)a.h;
        return down && on_second;
    }
    SDL_Rect a = modern_area(menu_moved());
    SDL_RenderCoordinatesFromWindow(primary.ren, wx, wy, x, y);
    *x = (*x - (float)a.x) / (float)a.w, *y = (*y - (float)a.y) / (float)a.h;
    return down && !on_second;
}

int display_menu_point(float wx, float wy, int *lx, float *ly) {
    SDL_FRect m;
    float px, py;
    if (!tm_on || !menu_rect(&primary, &m)) return 0;
    SDL_RenderCoordinatesFromWindow(primary.ren, wx, wy, &px, &py);
    *lx = (int)SDL_floorf((px - m.x) * bui_w / m.w), *ly = (py - m.y) * bui_h / m.h;
    return 1;
}

int display_battle_layer_point(int lx, int ly, float *wx, float *wy) {
    int cw, ch, sx, sy, rw, rh;
    SDL_FRect m;
    if (tm_on && menu_rect(&primary, &m))
        return SDL_RenderCoordinatesToWindow(primary.ren, m.x + (lx + 0.5f) * m.w / bui_w, m.y + (ly + 0.5f) * m.h / bui_h, wx, wy);
    if (!bui_on || !layer_rect(&primary, &sx, &sy, &rw, &rh)) return 0;
    content_size(&primary, &cw, &ch);
    SDL_FRect d = dest_rect(&primary);
    float cx = (lx + 0.5f) * rw / bui_w + sx, cy = (ly + 0.5f) * rh / bui_h + sy;
    return SDL_RenderCoordinatesToWindow(primary.ren, d.x + cx * d.w / cw, d.y + cy * d.h / ch, wx, wy);
}

void display_capture(const char *path) { snprintf(capture_path, sizeof capture_path, "%s", path); }
