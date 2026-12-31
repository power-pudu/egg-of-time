/* Single screen mode: the boot, title and Game Settings screens, which the DS spreads over both screens, laid
 * out on the main (top) screen, for devices with one screen. Off (EGG_SINGLE_SCREEN=0) the main screen is the
 * top screen.
 *
 * The running scene is the game's own: Scene::run (main 0x0202514c), which every scene runs in, stores the
 * scene's secondary base (scene + 8) at 0x0207088c (func 0x02025d30), where the VBlank handler finds it. That
 * base's vtable names the scene class. Being game memory, it is right after loading a save state too.
 *   - Logos (ov007): first "Licensed by Nintendo" on the bottom screen alone, then Square Enix in the middle
 *     of the top screen and Mobiclip in the middle of the bottom one, on the same plain backdrop. Shown: the
 *     bottom screen while the top one is blank, then both logos stacked.
 *   - Title (ov007): logo and pendulum on the top screen. The bottom screen shows "Touch to Start" (title
 *     state 8), with the copyright once the logo has formed; a touch or START opens the menu (phase 7), the
 *     buttons (New Game...) on the bottom screen. The main screen gets the copyright, "Press any button to
 *     start" (blinking with the game's own prompt) and then the menu buttons, left of the pendulum and
 *     right above the copyright; any button stands in for the touch. In the menu, SELECT also opens the
 *     runtime's menu (not shown on screen).
 *   - Game Settings (ov007, after New Game): the options on the bottom screen, the highlighted one's
 *     description on the top screen. The main screen shows Battle Mode and Movies with the description under
 *     the highlighted one; Game Mode is left out (single screen mode plays Classic, except on Android, where its
 *     row is shown: compose_settings) and SELECT reads
 *     "System settings" instead of the game's "Defaults": it opens the runtime's menu (system_menu.c).
 *   - Name entry (ov012): the character on a patch of grass on the top screen, the keyboard, name and
 *     portrait filling the bottom screen. The main screen shows the top screen while the character appears
 *     and after the name is accepted (the character's animation), the bottom screen while the name is entered.
 *   - Field menu (ov012, X), its Main Menu page: the party, location, time and gold on the top screen, the
 *     command icons and the description on the bottom one. The main screen shows the party as three compact
 *     cards (portrait, name and LV, HP, MP) built from the game's panels, the icons, then one bar with the time,
 *     the location and the gold, and the description; the "Main Menu" title is left out.
 *   - Its Equipment page: the member's portrait, stats and EXP on the top screen, the members (L/R), the four
 *     slots (or, while an item is chosen, the slot and the item list) and the description on the bottom one.
 *     The main screen shows the members, the name, LV, HP and MP, the stats packed closer, the slots in a 2x2
 *     grid (the slot being changed and two rows of the list while choosing) and the description; the portrait
 *     shows as a strip across the eyes beside the element; the title and the items' power are left out.
 *   - Its Inventory page: the party's HP and MP on the top screen, the items (and, once one is used, the
 *     member cards to use it on) on the bottom one. The main screen shows the bottom screen; while choosing
 *     who uses the item, with the item's bar moved to the top and a line per member (name, HP, MP) under it.
 *   - Its Techs page: the member's HP, MP and the tech's cost on the top screen, the techs on the bottom one, then
 *     the cards as in the Inventory. The main screen shows the bottom screen with the member's HP and MP added
 *     under the category; choosing who a tech is used on, as in the Inventory.
 *   - Its Party page: the party's sprites and their Dual and Triple techs (four boxes) on the top screen, all
 *     members' cards and the description on the bottom one. The main screen shows the bottom screen with the
 *     sprites under the party's cards, or with Y (and back) the top screen; a hint names the other view.
 *   - Its Save page: the highlighted file's party, location, time and gold on the top screen, the three files on
 *     the bottom one. The main screen shows the files narrowed at the left, the file's members (portrait, LV, HP
 *     and MP) at the right, then the time, location and gold in one bar as on the Main Menu page.
 *   - Its Settings page: every option's value on the top screen, the tabs, four options and "Defaults" on
 *     the bottom one. The main screen shows the bottom screen; on the first tab without Game Mode (single
 *     screen mode plays Classic, except on Android), the other options moved up. SELECT reads "System settings" instead
 *     of "Defaults": it opens the runtime's menu, as in Game Settings.
 *   - Its Bestiary page: the monster and its panel on the top screen, the tabs, a list of four (number, name) and
 *     the count discovered on the bottom one. The main screen shows the top screen with the tabs over its title,
 *     the monster in its full height, the panel's text packed in two columns at its top and the list's four buttons
 *     under it, the share discovered beside the name.
 *   - Shops (ov012): each member's sprite, name and attack and defense (now and with the item highlighted) on the
 *     top screen; Buy / Sell / Equip, the categories, the gold, the item's panel, the list or the quantity on the
 *     bottom one, with the item's description in the help bar. The main screen shows the bottom screen moved up into
 *     the gap under the tabs, the item's panel packed to make room for the description in a box under it, and, in
 *     place of the help bar, every member's name and the stat the item changes as lines
 *     of text, three to a line. Equip opens the Equipment page.
 *   - Arena of the Ages (ov013), a monster's page: its name, wins, HP, element and sprite, then its stats (or with
 *     Toggle Display nothing in their place) on the top screen; Train Monster, Toggle Display and Release Monster
 *     stacked and the help bar on the bottom one. The main screen shows the top screen with the sprite moved up
 *     beside the name and the stats under it, then the three buttons narrowed into one row, then the help bar;
 *     Left/Right move between the buttons like Up/Down.
 *     Train Monster then shows the same top screen (on its last page with the item chosen as a fifth line) over
 *     three pages on the bottom one: a prompt to choose an item and an era, the items (a tab bar, a grid of two
 *     columns and the help bar), and the five eras stacked. The main screen shows the top screen with the prompt
 *     under it, then the bottom screen with its items (or eras) packed closer and the stats as lines of text under
 *     them.
 *   - The Arena's shop (ov013): the title and the monster's name, wins, HP, element and sprite on the top screen;
 *     Buy / Sell and the funds, or a category's items (tabs, funds, price and stock, the list) on the bottom one.
 *     The main screen shows the title and the monster over Buy / Sell and the funds, the bottom screen for the
 *     items.
 *   - The Arena's battle starting (ov013): "Preparing arena for battle." in a box on the bottom screen, the top
 *     screen the same backdrop without it. The main screen shows the bottom screen.
 *   - The Arena's battle (ov013): the Pit with the monsters and the battle's text box on the top screen; the two
 *     monsters' panels (name, HP), the moves they use, the eight items in two columns of four and the help bar on
 *     the bottom one. The main screen shows the panels and moves, the Pit around the monsters, the items as four
 *     columns of two (the game's columns as rows: Left/Right and Up/Down swap while they are chosen), their buttons
 *     narrowed without the count, then the text box or, while an item is chosen, the help bar with its count.
 *   - After an Arena battle won (ov013): the monster in a spotlight on the top screen; the prize in a box and
 *     "Return to the stables." on the bottom one. The main screen shows the spotlight over the box and the button.
 *   - Staff credits (ov006): the logo, then a slideshow of artwork, on the top screen; the names scrolling up over a
 *     backdrop of gears on the bottom one, each line as wide as the screen (role at the left, name at the right).
 *     The main screen shows the artwork darkened, with the names over it in a black outline (compose_credits).
 *   - The game Clear screen (ov006, after the credits): "You've completed the game!", the party and the clear count on
 *     the top screen; a notice in a box ("You can now visit the Dimensional Vortex!", A) on the bottom one. The main
 *     screen shows the top screen's three lines packed closer over the box, made smaller, and the Yes / No buttons
 *     when shown (compose_clear), or the top screen alone without a box.
 *   - Extras (ov009, from the title's menu): the title bar and the logo on the top screen; the same title bar and
 *     logo with the buttons (Theater, Art Gallery...) and the description on the bottom one. The main screen shows
 *     the bottom screen.
 *   - Extras, the Theater (ov009): the title bar and the logo on the top screen, the movies (five shown, a scroll bar)
 *     and the help bar on the bottom one. The main screen shows the title bar, the whole list scrolling under the
 *     finger (extras_list.c) and the help bar (compose_theater).
 *   - Extras, the Art Gallery (ov009): the chosen illustration on the top screen (on black), the illustrations' list
 *     as the Theater's and the help bar on the bottom one. The main screen shows the titles in a narrow list with the
 *     illustration, made smaller, beside it, over the help bar with a "{Y} Full screen" button; Y shows the
 *     illustration alone (compose_gallery).
 *   - Extras, the Music Box (ov009): the title bar, the logo and the player (track number, title, Play/Stop) on the
 *     top screen, the tracks' list as the Theater's and the help bar on the bottom one. The main screen shows the
 *     player's Play / Stop bar, the list under it and the help bar (compose_music).
 *   - Extras, the Dojo (ov009): the title bar, the tech's animation, its users and names, and its description on the
 *     top screen; the tabs (L, Single / Dual / Triple Techs, R), the techs (four shown, with their users' faces) and
 *     "Techs learned" on the bottom one. The main screen shows the tabs, the list (narrowed) with the animation made
 *     smaller beside it, the description, and the help bar with "{Y} Full screen" as the Art Gallery's
 *     (compose_dojo).
 *   - Extras, the Item Encyclopedia (ov009): the title bar, the item's name and effects (left), its prices and where
 *     it is found (right) and its description on the top screen; the tabs (L, the kinds, R), the items (four shown,
 *     with their icons) and "Items obtained" on the bottom one. The main screen shows the top screen's two columns
 *     packed (the rows without text left out), the tabs, two rows of the list and the help bar with "{Y} Full
 *     screen" (compose_item_book).
 *   - Extras, the Ending Log (ov009): the title bar, the ending's picture and what it asks for on the top screen; the
 *     tabs (L, Timing / Notes / Image, R), the endings (four shown) and the help bar on the bottom one. The main
 *     screen shows the tabs, the list (narrowed) with the picture made smaller beside it, what it asks for, and the
 *     help bar with "{Y} Full screen" (compose_endings).
 *   - Extras, the Treasure Atlas (ov009): the world map of the era on the top screen; on the bottom one the eras'
 *     buttons, an era's maps (its name, four shown, the help bar), or a map with its chests. The main screen shows
 *     the eras and a map as the bottom screen; the maps as the era's name, the list (narrowed) with the world map
 *     made smaller beside it, and the help bar with "{Y} Full screen" (compose_atlas).
 *   - Age selector (ov012, time travel): the chosen age's map on the top screen, the ring of ages with the age's
 *     name, A Warp and B on the bottom one. The main screen shows the bottom screen with the ring and name moved
 *     left (a second picture of the bottom screen, swirl and buttons in place) and the map at half size beside the
 *     ring, centred together (compose_ages).
 *   - Widescreen (the top screen with its margins): the field, and the warp through a time gate (ov010): an
 *     affine BG with wraparound, whose margins the renderer draws as they are, under a star of sprites that
 *     covers the DS screen exactly, stretched across the margins (video.c); and the world map (ov002), whose
 *     margins are filled from its own map data (widescreen.c); and the race against Johnny in Lab 32 (ov011),
 *     whose road is an affine BG with wraparound (drawn as it is) and whose sky layers are 256-wide maps that
 *     repeat into the margins (video.c). Its sprites (the bikes, the HUD) stay within the 4:3 view, centred.
 *   - The Minimap setting: the field's and the world map's map panel (ov016, cFieldMenu and cWorldMenu, always on
 *     the bottom screen) made smaller in the top left of the main screen, drawn by the display over the picture
 *     (display.c), since the field's picture slides with camera smoothing and the map must not. Left out in
 *     battles and while the text box would be under it.
 *   - Everything else, the intro movie included, shows the top screen as it is; while the field is paused,
 *     with "{SELECT} System Settings" (SELECT as its button) at the bottom (the menu opens from there too). */
#include <stdlib.h>

#include <SDL3/SDL.h>

#include "attract.h"
#include "discord_presence.h"
#include "dispatch.h"
#include "display.h"
#include "rt.h"
#include "shop_list.h"
#include "equip_list.h"
#include "extras_list.h"
#include "game_list.h"
#include "ui_panel.h"
#include "ui_text.h"
#include "single_screen.h"
#include "mm_ages.h"
#include "mm_arena_battle.h"
#include "mm_battle.h"
#include "mm_game.h"
#include "mm_hint.h"
#include "modern_menu.h"
#include "movie.h"
#include "system_menu.h"
#include "ui_font.h"
#include "video.h"
#include "vpad.h"
#include "second_display.h"

enum { SCENE_OTHER, SCENE_LOGOS, SCENE_TITLE, SCENE_SETTINGS, SCENE_NAMING, SCENE_FIELD, SCENE_WARP, SCENE_OVERWORLD, SCENE_MENU, SCENE_EQUIP, SCENE_ITEMS, SCENE_TECHS, SCENE_BESTIARY, SCENE_OPTIONS, SCENE_PARTY, SCENE_SAVE, SCENE_SHOP, SCENE_RACE, SCENE_EPOCH_RIDE, SCENE_LAVOS_FALL, SCENE_AGES, SCENE_ARENA, SCENE_TRAIN, SCENE_TRAIN_ITEMS, SCENE_TRAIN_ERA, SCENE_ARENA_SHOP, SCENE_ARENA_PREP, SCENE_ARENA_BATTLE, SCENE_ARENA_RESULT, SCENE_CREDITS, SCENE_CLEAR, SCENE_EXTRAS, SCENE_THEATER, SCENE_GALLERY, SCENE_MUSIC, SCENE_DOJO, SCENE_ITEM_BOOK, SCENE_ENDINGS, SCENE_ATLAS, SCENE_MAP_VIEW };
typedef struct Scene { int kind; uint32_t obj; } Scene;
static uint32_t title_held; /* keys held since before the title started: not a press */
#define TITLE_STATE 0x4a  /* title scene: current state (halfword); +0x48 holds the requested one */
#define TITLE_WAITING 8   /* "Touch to Start", until the phase is the menu's */
#define TITLE_PHASE 0x38b6 /* title scene: phase (halfword): 0 and 3 the logo forming, 5 formed, 7 menu, 0x10 leaving */
#define TITLE_MENU 7      /* a touch before the logo has formed opens it through states 0-0x1e, one after in state 8 */
#define OBJ 0x1000u       /* DISPCNT: sprites on */
#define SETTINGS_ROW 0x3f00       /* Game Settings: cursor row (byte); +0x3f01 the row shown, +0x3f02 the column */
#define SETTINGS_ROW_SHOWN 0x3f01
#define NAMING_STATE 0x4e48 /* name entry: state (word): 0 the character and keyboard fading in, 1 entering, 2 accepted */
#define NAMING_ENTERING 1

#define MENU_PAGE 0x19c4      /* field menu (ov012, X): its current page object (Main Menu, Equipment...) */
#define MENU_MAIN GAME_ADDR(0x02159bf8u, 0x02159c58u) /* the Main Menu page's vtable */
#define MENU_EQUIP GAME_ADDR(0x021595fcu, 0x0215965cu) /* the Equipment page's: +4 its state (EQUIP_PICKING: choosing an item), +0x32c the slot */
#define MENU_ITEMS GAME_ADDR(0x02159774u, 0x021597d4u) /* the Inventory page's vtable */
#define MENU_TECHS GAME_ADDR(0x02159b30u, 0x02159b90u) /* the Techs page's */
#define MENU_PARTY GAME_ADDR(0x021596ccu, 0x0215972cu) /* the Party page's vtable */
#define MENU_SAVE GAME_ADDR(0x02159a10u, 0x02159a70u)  /* the Save page's */
#define MENU_OPTIONS GAME_ADDR(0x02159510u, 0x02159570u) /* the Settings page's: +0xa the tab, +0xc the row, +0xe the option (tab * 4 + row) */
#define OPTIONS_TAB 0xa
#define OPTIONS_ROW 0xc
#define OPTIONS_INDEX 0xe
#define CONFIG GAME_ADDR(0x020708d0u, 0x020708f0u) /* points to the save configuration: Game Mode byte 2 bit 7 (1 = Classic) */
#define EQUIP_STATE 0x4
#define EQUIP_PICKING 5
#define EQUIP_SLOT 0x32c
#define EQUIP_CHARACTER 0x6688 /* field menu scene: the Equipment page's character (id, byte), set as its data is
                                * shown; the page's own +0x332 is a place on the members bar, in the menu's order */

#define ARENA_PAGE 0x19c4      /* Arena of the Ages (ov013): its current page object, as the field menu's */
#define ARENA_MONSTER 0x02147688u /* the monster's page's vtable (+8 the button: 0 Train, 1 Toggle, 2 Release) */
#define ARENA_TRAIN 0x02147718u   /* Train Monster's pages: the prompt, */
#define ARENA_TRAIN_ITEMS 0x021477b0u /* the items, */
#define ARENA_TRAIN_ERA 0x0214783cu   /* the eras */
#define ARENA_PREP 0x02148838u /* ov013: the scene before an Arena battle ("Preparing arena for battle.") */
#define ARENA_BATTLE 0x02147f7cu /* ov013: an Arena battle */
/* ov003: a battle won, 0 from its start (cleared with the battle's state), 1 from its last enemy's fall to its end
 * (set by 0x02143cf0, before the fanfare and the results' texts). */
#define BATTLE_WON 0x02119520u
#define BATTLE_ACTING GAME_ADDR(0x0211af6bu, 0x0211af8bu) /* ov000: the member being commanded (0-2), 0xff: none */
#define ARENA_RESULT 0x021465c0u /* ov013: after an Arena battle (the prize, "Return to the stables.") */
#define ARENA_SHOP_BUY 0x2a4e /* the Arena's shop: its Buy button's sprite is shown (byte), on Buy / Sell only */

#define CURRENT_SCENE GAME_ADDR(0x0207088cu, 0x020708acu) /* the running scene's secondary base (scene + 8), set by Scene::run */

static Scene current(void) {
    Scene sc = {SCENE_OTHER, 0};
    uint32_t base = rt_r32(CURRENT_SCENE);
    if (!EGG_SINGLE_SCREEN || base >> 24 != 0x02) return sc;
    sc.obj = base - 8;
    uint32_t vt = rt_r32(base); /* the secondary base's vtable */
    if (rt_overlay_resident(7)) {
        if (vt == GAME_ADDR(0x0212ad68u, 0x0212abe8u)) sc.kind = SCENE_LOGOS;
        else if (vt == GAME_ADDR(0x0212aed4u, 0x0212ad54u)) sc.kind = SCENE_TITLE;
        else if (vt == GAME_ADDR(0x0212b300u, 0x0212b180u)) sc.kind = SCENE_SETTINGS;
    }
    if (vt == GAME_ADDR(0x02156880u, 0x021568e0u) && rt_overlay_resident(12)) sc.kind = SCENE_NAMING;
    if (vt == GAME_ADDR(0x02158b24u, 0x02158b84u) && rt_overlay_resident(12)) {
        uint32_t page = rt_r32(sc.obj + MENU_PAGE);
        if (page >> 24 == 0x02 && rt_r32(page) == MENU_MAIN) sc.kind = SCENE_MENU;
        if (page >> 24 == 0x02 && rt_r32(page) == MENU_EQUIP) sc.kind = SCENE_EQUIP;
        if (page >> 24 == 0x02 && rt_r32(page) == MENU_ITEMS) sc.kind = SCENE_ITEMS;
        if (page >> 24 == 0x02 && rt_r32(page) == MENU_TECHS) sc.kind = SCENE_TECHS;
        if (page >> 24 == 0x02 && rt_r32(page) == MENU_OPTIONS) sc.kind = SCENE_OPTIONS;
        if (page >> 24 == 0x02 && rt_r32(page) == MENU_PARTY) sc.kind = SCENE_PARTY;
        if (page >> 24 == 0x02 && rt_r32(page) == MENU_SAVE) sc.kind = SCENE_SAVE;
    }
    if (vt == GAME_ADDR(0x021575f0u, 0x02157650u) && rt_overlay_resident(12)) sc.kind = SCENE_SHOP; /* ov012: a shop */
    if (vt == 0x0219fc8cu && rt_overlay_resident(18)) sc.kind = SCENE_BESTIARY; /* ov018: the menu's Bestiary */
    if (vt == GAME_ADDR(0x02115558u, 0x02115578u) && rt_overlay_resident(0)) sc.kind = SCENE_FIELD; /* ov000: towns, maps, battles */
    if (vt == 0x0212535cu && rt_overlay_resident(10)) sc.kind = SCENE_WARP;  /* ov010: travel through a time gate */
    if (vt == 0x02120a68u && rt_overlay_resident(2)) sc.kind = SCENE_OVERWORLD; /* ov002: the world map */
    if (vt == 0x02121544u && rt_overlay_resident(2) && rt_overlay_resident(5)) sc.kind = SCENE_MAP_VIEW; /* the world map's whole era map */
    if (vt == 0x02148574u && rt_overlay_resident(11)) sc.kind = SCENE_RACE; /* ov011: the race against Johnny (Lab 32) */
    if (vt == 0x02148d3cu && rt_overlay_resident(11)) sc.kind = SCENE_EPOCH_RIDE; /* ov011: the Epoch's cockpit over the lava */
    if (vt == 0x02148b48u && rt_overlay_resident(11)) sc.kind = SCENE_LAVOS_FALL; /* ov011: Lavos falling through space to the planet */
    if (vt == GAME_ADDR(0x02158290u, 0x021582f0u) && rt_overlay_resident(12)) sc.kind = SCENE_AGES; /* ov012: the age selector (time travel) */
    if (vt == 0x02127c40u && rt_overlay_resident(6)) sc.kind = SCENE_CREDITS; /* ov006: the staff credits */
    if (vt == 0x0212792cu && rt_overlay_resident(6)) sc.kind = SCENE_CLEAR;   /* ov006: the game Clear screen */
    if (vt == 0x0214d6b0u && rt_overlay_resident(9)) sc.kind = SCENE_EXTRAS; /* ov009: the title's Extras menu */
    if (vt == 0x0214df5cu && rt_overlay_resident(9)) sc.kind = SCENE_THEATER; /* ov009: Extras, the Theater */
    if (vt == 0x0214f078u && rt_overlay_resident(9)) sc.kind = SCENE_GALLERY; /* ov009: Extras, the Art Gallery */
    if (vt == 0x0214f970u && rt_overlay_resident(9)) sc.kind = SCENE_MUSIC; /* ov009: Extras, the Music Box */
    if (vt == 0x02152204u && rt_overlay_resident(9)) sc.kind = SCENE_DOJO; /* ov009: Extras, the Dojo */
    if (vt == 0x02153080u && rt_overlay_resident(9)) sc.kind = SCENE_ITEM_BOOK; /* ov009: Extras, the Item Encyclopedia */
    if (vt == 0x0215466cu && rt_overlay_resident(9)) sc.kind = SCENE_ENDINGS; /* ov009: Extras, the Ending Log */
    if (vt == 0x021548d4u && rt_overlay_resident(9)) sc.kind = SCENE_ATLAS; /* ov009: Extras, the Treasure Atlas */
    if (vt == ARENA_PREP && rt_overlay_resident(13)) sc.kind = SCENE_ARENA_PREP;
    if (vt == ARENA_BATTLE && rt_overlay_resident(13)) sc.kind = SCENE_ARENA_BATTLE;
    if (vt == ARENA_RESULT && rt_overlay_resident(13)) sc.kind = SCENE_ARENA_RESULT;
    if (vt == 0x0214a550u && rt_overlay_resident(13)) sc.kind = SCENE_ARENA_SHOP; /* ov013: the Arena's shop */
    if (vt == 0x02147460u && rt_overlay_resident(13)) { /* ov013: the Arena of the Ages */
        uint32_t page = rt_r32(sc.obj + ARENA_PAGE);
        uint32_t pvt = page >> 24 == 0x02 ? rt_r32(page) : 0;
        if (pvt == ARENA_MONSTER) sc.kind = SCENE_ARENA;
        else if (pvt == ARENA_TRAIN) sc.kind = SCENE_TRAIN;
        else if (pvt == ARENA_TRAIN_ITEMS) sc.kind = SCENE_TRAIN_ITEMS;
        else if (pvt == ARENA_TRAIN_ERA) sc.kind = SCENE_TRAIN_ERA;
    }
    return sc;
}

/* The bottom screen's engine registers (POWCNT1 bit 15: engine A on the top screen). */
static uint32_t bottom_io(void) { return (io_get16(0x304) & 0x8000) ? 0x1000u : 0; }

static int title_waiting(Scene sc) {
    return sc.kind == SCENE_TITLE && rt_r16(sc.obj + TITLE_STATE) == TITLE_WAITING &&
           rt_r16(sc.obj + TITLE_PHASE) < TITLE_MENU;
}

/* The title's menu, two a row on the main screen (title_buttons), System Settings after the game's entries: the D-pad
 * is ours, and moves the game's cursor, whose sprite is hidden: title_buttons draws it. */
#define TITLE_ENTRIES 5
#define TITLE_COUNT 0x3968  /* how many entries (byte) */
#define TITLE_CURSOR 0x3a38 /* the entry the cursor is on (byte) */
#define TITLE_IDLE 0x3a44   /* frames without a key: the intro plays again (halfword) */
#define TITLE_FRAME 0x2cc2  /* the cursor's sprite: bit 0 shown (halfword) */
static int on_settings;
static SDL_AtomicInt a_opens_menu;

static uint32_t title_menu_keys(Scene sc, uint32_t keys) {
    static uint32_t held;
    uint32_t dirs = KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT, pressed = keys & ~held;
    int n = rt_r8(sc.obj + TITLE_COUNT), at = rt_r8(sc.obj + TITLE_CURSOR);
    static int game_at;
    held = keys;
    int menu = rt_r16(sc.obj + TITLE_PHASE) == TITLE_MENU, ours = ss_main_alone() && menu && n >= 1 && n <= TITLE_ENTRIES;
    if (!ours || at != game_at) on_settings = 0; /* a touch moved the game's */
    if (ours) {
        int was = on_settings ? n : at, to = was, all = n + 1;
        if (pressed & KEY_DOWN) to = (was + 2) % all;
        else if (pressed & KEY_UP) to = (was + all - 2) % all;
        else if (pressed & (KEY_LEFT | KEY_RIGHT)) to = SDL_min(was ^ 1, n);
        if (to != was) {
            on_settings = to == n;
            if (to < n) rt_w8(sc.obj + TITLE_CURSOR, (uint8_t)(at = to));
            rt_w16(sc.obj + TITLE_IDLE, 0), rt_menu_cursor_sound();
        }
        keys &= ~dirs;
        if (on_settings) keys &= ~KEY_A;
    }
    uint16_t shown = rt_r16(sc.obj + TITLE_FRAME);
    if (menu && (shown & 1) == ours) rt_w16(sc.obj + TITLE_FRAME, (uint16_t)(shown ^ 1));
    game_at = at;
    SDL_SetAtomicInt(&a_opens_menu, on_settings);
    return keys;
}

uint32_t ss_title_a(uint32_t keys, int menu_open) {
    static uint32_t held;
    static int opens;
    if (keys & ~held & KEY_A) opens = SDL_GetAtomicInt(&a_opens_menu) && !menu_open;
    held = keys;
    return opens && keys & KEY_A ? (keys & ~KEY_A) | KEY_SELECT : keys;
}

/* Game Settings: the cursor stops at UI Style (draw_style_row) before the game's own rows, 0 Game Mode, 1 Battle Mode and
 * 2 Movies, and goes around through it. There the game's row stays where it was but is drawn unlit (patches.c), and Left
 * and Right are the style's (main.c). The press that leaves it becomes the one Up or Down that brings the game to the row
 * that is next. */
static SDL_AtomicInt style_on, style_row, style_shown; /* shown: in the frame on the screens, as SETTINGS_ROW_SHOWN is */
static int style_drawn;                                /* in the one the game is drawing */
int ss_style_cursor(void) { return SDL_GetAtomicInt(&style_on); }
int ss_style_draws(int new_frame) {
    if (new_frame) SDL_SetAtomicInt(&style_shown, style_drawn), style_drawn = ss_style_cursor();
    return style_drawn;
}
static void style_set(int on) { SDL_SetAtomicInt(&style_on, on), SDL_SetAtomicInt(&style_shown, on), style_drawn = on; }
void ss_style_open(void) { style_set(1); }
void ss_style_enter(void) { SDL_SetAtomicInt(&style_on, 1); }
int ss_style_row(void) { return SDL_GetAtomicInt(&style_row); }
static uint32_t settings_held, settings_move; /* the keys before; the direction the game gets for the press being held... */
static int settings_to;                       /* ...until it is on this row */

/* Without the Game Mode row (ss_classic_only), the game's cursor leaves row 0 (a pulsed Down, so the scene sees a fresh
 * press once it takes input). SELECT, the game's "Defaults", is kept for "System settings", but with both screens shown. */
static uint32_t settings_keys(Scene sc, uint32_t keys) {
    const uint32_t ways = KEY_UP | KEY_DOWN;
    int first = ss_classic_only() ? 1 : 0, row = rt_r8(sc.obj + SETTINGS_ROW);
    uint32_t press = keys & ~settings_held & ways;
    settings_held = keys;
    if (ss_enabled()) keys &= ~KEY_SELECT;
    if (rt_touch_down) SDL_SetAtomicInt(&style_on, 0); /* the game's own rows and buttons */
    if (row < first) {
        keys &= ~(ways | (ss_style_cursor() ? KEY_LEFT | KEY_RIGHT : 0));
        return rt_frame_count & 2 ? keys | KEY_DOWN : keys;
    }
    if (!(keys & ways)) settings_move = 0;
    if (press) {
        int down = (press & KEY_DOWN) != 0, on = ss_style_cursor();
        settings_to = down != on ? 2 : first; /* the last row this way, or the one next to UI Style */
        settings_move = !on ? (down ? KEY_DOWN : KEY_UP) : (settings_to - row + 3) % 3 == 1 ? KEY_DOWN : KEY_UP;
        if (on || row == settings_to) SDL_SetAtomicInt(&style_on, !on);
        if (row == settings_to) rt_menu_cursor_sound(); /* the game's cursor does not move */
    }
    keys &= ~ways;
    if (ss_style_cursor()) return keys & ~(KEY_LEFT | KEY_RIGHT);
    return row == settings_to ? keys : keys | settings_move;
}

/* Equipment page, browsing: the slots form a 2x2 grid on the main screen (Weapon, Helm / Armor, Accessory), so the
 * D-pad moves in it. The game moves through them in a column with Up/Down (Right chooses an item, like A): a
 * press becomes the one Up or Down that reaches the slot in that direction, if there is one. Down and Up within
 * a column skip a slot: the cursor is put on the slot between first (unseen: the game draws it only after
 * moving on), so the game's own move lands on the target. While choosing an item, the list is beside the slot
 * as on the DS, but Left (the game's way back to the slots, like B) is left out: only B goes back. With both
 * screens shown (ss_classic_only off) the slots are the game's own column, and so are its keys. */
static uint32_t equip_held, equip_key; /* the key held for the game until the cursor is on the slot */
static int equip_to = -1, equip_wait;

static uint32_t equip_keys(Scene sc, uint32_t keys) {
    uint32_t page = rt_r32(sc.obj + MENU_PAGE), dirs = KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT;
    uint32_t pressed = keys & ~equip_held;
    equip_held = keys;
    uint32_t state = rt_r32(page + EQUIP_STATE);
    if (!ss_main_alone()) {
        equip_to = -1;
        return keys;
    }
    if (state != 0) {
        equip_to = -1;
        return state == EQUIP_PICKING ? keys & ~KEY_LEFT : keys; /* the list: Left would leave it, as B does */
    }
    uint32_t v = rt_r32(page + EQUIP_SLOT);
    int slot = (int)(v & 3), to = -1;
    if (equip_to >= 0) {
        if (equip_to == slot || ++equip_wait > 30) equip_to = -1; /* there, or the game took none */
        return equip_to >= 0 ? (keys & ~dirs) | equip_key : keys & ~dirs;
    }
    if ((pressed & KEY_RIGHT) && !(slot & 1)) to = slot + 1;
    if ((pressed & KEY_LEFT) && (slot & 1)) to = slot - 1;
    if ((pressed & KEY_DOWN) && slot < 2) to = slot + 2;
    if ((pressed & KEY_UP) && slot >= 2) to = slot - 2;
    keys &= ~dirs;
    if (to < 0) return keys;
    if (to - slot == 2 || slot - to == 2) rt_w32(page + EQUIP_SLOT, (v & ~3u) | (uint32_t)(slot + to) / 2);
    equip_to = to, equip_wait = 0, equip_key = to > slot ? KEY_DOWN : KEY_UP;
    return keys | equip_key;
}

/* Field menu, Settings page, without Game Mode (tab 0, row 0: single screen mode always plays Classic, kept
 * so whatever sets it). The cursor leaves row 0 with a pulsed Down, as in Game Settings; Up from Battle
 * Mode puts the cursor on row 0 first (unseen), so the game's own Up wraps to the last option. With both
 * screens shown (ss_classic_only off) the row is the game's own. */
static int options_wrap; /* row 0 stands in for Battle Mode until the game takes the Up */

static uint32_t options_keys(Scene sc, uint32_t keys) {
    if (!ss_classic_only()) {
        options_wrap = 0;
        return keys;
    }
    uint32_t page = rt_r32(sc.obj + MENU_PAGE);
    int row = rt_r8(page + OPTIONS_ROW);
    if (rt_r8(page + OPTIONS_TAB) != 0) row = -1;
    if (row == 1 && (keys & KEY_UP)) {
        rt_w8(page + OPTIONS_ROW, 0);
        rt_w8(page + OPTIONS_INDEX, 0);
        options_wrap = 1;
        return keys;
    }
    if (row != 0) {
        options_wrap = 0;
        return keys;
    }
    if (options_wrap && (keys & KEY_UP)) return keys;
    options_wrap = 0;
    keys &= ~(KEY_UP | KEY_DOWN | KEY_A);
    return rt_frame_count & 2 ? keys | KEY_DOWN : keys;
}

/* Party page: Y (unused by the game there) switches the main screen between the members and the Dual and
 * Triple techs. The techs view hides the cursor, so it keeps the D-pad and A from the game. With both screens
 * shown (ss_classic_only off) there is no techs view: the keys are the game's. */
static int party_techs;
static uint32_t party_held;

static uint32_t party_keys(uint32_t keys) {
    if (!ss_main_alone()) {
        party_held = keys;
        return keys;
    }
    if (keys & ~party_held & KEY_Y) party_techs = !party_techs;
    party_held = keys;
    keys &= ~KEY_Y;
    return party_techs ? keys & ~(KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_A) : keys;
}

/* Arena monster page: the buttons are side by side on the main screen, so Left/Right move between them as the
 * game's Up/Down do (with both screens shown, ss_classic_only off, the game's own keys). */
static uint32_t arena_keys(uint32_t keys) {
    if (!ss_main_alone()) return keys;
    uint32_t moved = (keys & KEY_LEFT ? KEY_UP : 0) | (keys & KEY_RIGHT ? KEY_DOWN : 0);
    return (keys & ~(KEY_LEFT | KEY_RIGHT)) | moved;
}

/* Arena battle: while an item is chosen (arena_choosing, from the picture), the main screen shows the game's columns
 * of items as rows, so Left/Right move as the game's Up/Down and Up/Down as its Left/Right. */
static SDL_AtomicInt arena_choosing;
static uint32_t arena_battle_keys(uint32_t keys) {
    if (!mm_arena_battle_choosing() && (!ss_main_alone() || !SDL_GetAtomicInt(&arena_choosing))) return keys;
    uint32_t moved = (keys & KEY_LEFT ? KEY_UP : 0) | (keys & KEY_RIGHT ? KEY_DOWN : 0) |
                     (keys & KEY_UP ? KEY_LEFT : 0) | (keys & KEY_DOWN ? KEY_RIGHT : 0);
    return (keys & ~(KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN)) | moved;
}

static SDL_AtomicInt turned_off;

int ss_enabled(void) { return EGG_SINGLE_SCREEN && !SDL_GetAtomicInt(&turned_off); }
void ss_set_enabled(int on) { SDL_SetAtomicInt(&turned_off, !on); }
int ss_main_alone(void) { return ss_enabled() && display_main_only(); }
#ifdef __ANDROID__
int ss_classic_only(void) { return attract_running() || (ss_main_alone() && second_display_tv()); } /* TV mode: no touch there, as on the PC */
#else
int ss_classic_only(void) { return attract_running() || (ss_main_alone() && !vpad_enabled()); } /* EGG_VPAD=1: as on Android (tests) */
#endif

/* Game Mode held at Classic while ss_classic_only (the attract mode's battles are the SNES's on a phone and with both screens shown too), and with
 * the modern menus, which do not list it on one screen: mm_battle.c draws its windows, or its buttons by touch. Set each frame outside battle (overlay 3): a battle keeps the
 * interface it was started in, and a Game Mode chosen with both screens shown goes back once the layout shows the main
 * screen alone again. */
static void hold_mode(void) {
    uint32_t cfg = rt_r32(CONFIG);
    static int was_modern;
    int touch = !ss_classic_only(), modern = mm_modern();
    mm_battle_mode_back();
    if (!(ss_main_alone() || attract_running()) || rt_overlay_resident(3) || cfg >> 24 != 0x02) return;
    int classic = !touch || modern, back = was_modern && !classic; /* the DS menus chosen: its touch menu again */
    was_modern = modern;
    if (!classic && !back) return;
    if (rt_r8(cfg + 2) >> 7 != classic) mm_config_write(MM_CFG_MODE, classic);
}

/* The top screen shown alone on an Extras page with a picture (the Art Gallery's, the Dojo's: extras_full_shown):
 * Y shows it, and Y, A or B the page again. Those keys are the runtime's while it is shown, and the one that ended it
 * until let go (the game would leave, or choose). */
static int extras_full;
static uint32_t extras_prev, extras_held;

/* Whether the Treasure Atlas shows a map (its open page, the scene's +0x19c8: vtable 0x02155d18): the game's keys
 * alone there, no Y button. */
static int atlas_map_shown(Scene sc) {
    uint32_t page = rt_r32(sc.obj + 0x19c8u);
    return page >> 24 == 0x02 && rt_r32(page) == 0x02155d18u;
}

static uint32_t extras_full_keys(uint32_t keys) {
    uint32_t pressed = keys & ~extras_prev;
    extras_prev = keys;
    if (pressed & KEY_Y) extras_full = !extras_full, extras_held |= KEY_Y;
    else if (extras_full && pressed & (KEY_A | KEY_B)) extras_full = 0, extras_held |= pressed & (KEY_A | KEY_B);
    extras_held &= keys;
    return keys & ~extras_held & ~(extras_full ? KEY_A | KEY_B | KEY_Y : 0u);
}

/* The last scene known before a movie (the movie's overlay loaded over the Theater's: none known while it plays). */
static int scene_before_movie = SCENE_OTHER;

uint32_t ss_movie_skip_keys(void) {
    int kind = current().kind;
    if (kind != SCENE_OTHER) scene_before_movie = kind;
    return ss_enabled() && scene_before_movie == SCENE_THEATER ? KEY_B : 0u;
}

/* UI Style set to a modern one on the DS's Game Settings: B leaves it, and its result is read as that page's own state
 * (ss_restyled, patches.c): the front end makes it again, now ours. */
static int restyling;
int ss_restyled(void) { return restyling ? restyling = 0, 1 : 0; }

uint32_t ss_game_keys(uint32_t keys) {
    static int seen = SCENE_OTHER;
    hold_mode();
    Scene sc = current();
    if (sc.kind == SCENE_SETTINGS && (restyling || (mm_modern() && !sysmenu_is_open()))) {
        if (!restyling) mm_new_keep(1);
        restyling = 1;
        return rt_frame_count & 2 ? KEY_B : 0;
    }
    if (sc.kind != SCENE_SETTINGS && sc.kind != SCENE_OTHER) style_set(0), settings_held = keys;
    if (sc.kind == SCENE_SETTINGS) return settings_keys(sc, keys);
    if (!ss_enabled()) sc.kind = SCENE_OTHER;
    static uint32_t movie_held; /* B that stopped a movie: the game's again once let go (not to play it anew) */
    movie_held &= keys;
    if (sc.kind != SCENE_OTHER) scene_before_movie = sc.kind;
    if (scene_before_movie == SCENE_THEATER && movie_running()) { /* a movie the game plays: B stops it, as START; A
                                                                      * (the game's own skip there) does not */
        movie_held |= keys & KEY_B;
        keys &= ~KEY_A;
        return movie_held ? (keys & ~KEY_B) | KEY_START : keys;
    }
    keys &= ~movie_held;
    if (sc.kind != seen) { /* a scene started */
        seen = sc.kind;
        title_held = keys;
        equip_to = -1;
        options_wrap = 0;
        party_techs = 0;
        party_held = keys;
        extras_full = 0, extras_prev = keys, extras_held = 0;
    }
    if (sc.kind == SCENE_GALLERY || sc.kind == SCENE_DOJO || sc.kind == SCENE_ITEM_BOOK || sc.kind == SCENE_ENDINGS ||
        (sc.kind == SCENE_ATLAS && !atlas_map_shown(sc)))
        return extras_full_keys(keys);
    if (sc.kind == SCENE_EQUIP) return equip_keys(sc, keys);
    if (sc.kind == SCENE_OPTIONS) return options_keys(sc, keys);
    if (sc.kind == SCENE_PARTY) return party_keys(keys);
    if (sc.kind == SCENE_ARENA) return arena_keys(keys);
    if (sc.kind == SCENE_ARENA_BATTLE) return arena_battle_keys(keys);
    if (sc.kind == SCENE_TITLE) keys = title_menu_keys(sc, keys);
    else SDL_SetAtomicInt(&a_opens_menu, 0);
    if (!title_waiting(sc)) return keys;
    title_held &= keys;
    return keys & ~title_held ? keys | KEY_START : keys;
}

/* ---- composition ---- */

#define BLACK 0xFF000000u

/* Where each main screen pixel was taken from (HD art and fonts follow it there, video.c): an index into the top
 * screen, SCREEN_W * SCREEN_H plus one into the bottom screen, or -1. Kept by put and cp, the composing's copies;
 * a pixel drawn some other way keeps a stale entry, which video.c drops as the colours no longer match; where they
 * may match by chance (a picture's white over a letter's) it is dropped here (painted). */
static uint32_t *o_main;
static int32_t *o_map, *o_pending; /* o_pending: the origins, cleared once something is put together */
static uint32_t *o_under; /* by main pixel: the colour a letter moved there was put over (0: none) */
static const uint32_t *o_top, *o_bottom;

static int32_t origin_of(const uint32_t *s) {
    enum { N = SCREEN_W * SCREEN_H };
    if (s >= o_top && s < o_top + N) return (int32_t)(s - o_top);
    if (s >= o_bottom && s < o_bottom + N) return N + (int32_t)(s - o_bottom);
    if (o_main && s >= o_main && s < o_main + N) return o_map[s - o_main];
    return -1;
}

/* A tap the runtime answers itself (SS_TAP_*), on this rectangle of the main screen. */
static SsTaps *o_taps;

static void add_tap(int x0, int y0, int x1, int y1, int action, int bx, int by) {
    if (o_taps && o_taps->n < (int)SDL_arraysize(o_taps->tap))
        o_taps->tap[o_taps->n++] = (SsTap){(short)x0, (short)y0, (short)x1, (short)y1, (short)action, (short)bx, (short)by};
}

/* The origins cleared, the first time the main screen is put together from pieces. */
static void origins_ready(void) {
    if (!o_pending) return;
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) o_pending[i] = -1, o_under[i] = 0;
    o_map = o_pending, o_pending = NULL;
}

/* Columns x0 to x1 - 1 of rows y0 to y1 - 1 of the main screen drawn over: taken from nowhere. */
static void painted(int x0, int y0, int x1, int y1) {
    for (int y = y0; o_map && y < y1; y++)
        for (int x = x0; x < x1; x++) o_map[y * SCREEN_W + x] = -1, o_under[y * SCREEN_W + x] = 0;
}

void ss_painted(const uint32_t *d, int n) {
    if (d < o_main || d >= o_main + SCREEN_W * SCREEN_H) return;
    int at = (int)(d - o_main), x = at % SCREEN_W, y = at / SCREEN_W;
    painted(x, y, x + n, y + 1);
}

/* The letters the lists draw (ss_letter), by main pixel, and their colours. */
static struct { uint32_t art, now; uint8_t row; } letters[SCREEN_W * SCREEN_H];
static uint16_t letter_palette[16][16];
static int letter_rows;

static uint16_t bgr555(uint32_t c) { return (uint16_t)((c >> 3 & 31) | (c >> 11 & 31) << 5 | (c >> 19 & 31) << 10); }

void ss_letter(const uint32_t *d, uint32_t art, uint32_t under, const uint32_t *colours) {
    if (!art || !o_map || d < o_main || d >= o_main + SCREEN_W * SCREEN_H) return;
    uint16_t c[4] = {0, bgr555(colours[1]), bgr555(colours[2]), bgr555(colours[3])};
    int row = 0;
    while (row < letter_rows && memcmp(letter_palette[row], c, sizeof c)) row++;
    if (row == (int)SDL_arraysize(letter_palette)) return; /* no room: the letter as it is */
    if (row == letter_rows) memcpy(letter_palette[letter_rows++], c, sizeof c);
    size_t i = (size_t)(d - o_main);
    letters[i].art = art, letters[i].now = *d, letters[i].row = (uint8_t)row;
    o_map[i] = SS_LETTER, o_under[i] = under;
}

void ss_letter_source(int i, uint32_t now, VideoHd *hd) {
    if (letters[i].now == now) *hd = (VideoHd){letters[i].art, (uint8_t)(VIDEO_HD_OWN | letters[i].row), 16, 0, bgr555(o_under[i])};
}

const uint16_t *ss_letter_palette(void) { return letter_palette[0]; }

/* *d = *s, d's origin s's. */
static void put(uint32_t *d, const uint32_t *s) {
    origins_ready();
    if (o_map && d >= o_main && d < o_main + SCREEN_W * SCREEN_H) o_map[d - o_main] = origin_of(s), o_under[d - o_main] = 0;
    *d = *s;
}

/* A letter's pixel (text alone, its background left as it is): *d = *s, and the colour it covers is the one its HD
 * art's clear texels show (the background where it came from was another: each letter showed a box). */
static void put_text(uint32_t *d, const uint32_t *s) {
    if (o_map && d >= o_main && d < o_main + SCREEN_W * SCREEN_H) o_under[d - o_main] = *d | 0xFF000000u;
    put(d, s);
}

/* memcpy into the main screen, with the pixels' origins. */
static void cp(uint32_t *d, const uint32_t *s, size_t bytes) {
    size_t n = bytes / 4;
    origins_ready();
    if (o_map && d >= o_main && d < o_main + SCREEN_W * SCREEN_H) {
        size_t at = (size_t)(d - o_main), m = SDL_min(n, (size_t)SCREEN_W * SCREEN_H - at);
        int32_t o = origin_of(s);
        int from_main = s >= o_main && s < o_main + SCREEN_W * SCREEN_H;
        memset(&o_under[at], 0, m * 4);
        for (size_t i = 0; i < m; i++) o_map[at + i] = o < 0 ? -1 : from_main ? o_map[s - o_main + i] : o + (int32_t)i;
    }
    memcpy(d, s, bytes);
}

/* Copies the non-black pixels of rows [y0, y1) of src into dst, moved by (dx, dy). */
static void overlay(uint32_t *dst, const uint32_t *src, int y0, int y1, int dx, int dy) {
    for (int y = y0; y < y1; y++) {
        int ty = y + dy;
        if (ty < 0 || ty >= SCREEN_H) continue;
        for (int x = 0; x < SCREEN_W; x++) {
            int tx = x + dx;
            const uint32_t *pp = &src[y * SCREEN_W + x];
            uint32_t p = *pp;
            if (p != BLACK && tx >= 0 && tx < SCREEN_W) put(&dst[ty * SCREEN_W + tx], pp);
        }
    }
}

/* Title layout on the main screen: the free area left of the resting pendulum. */
#define FREE_CX 95       /* centre column */
#define FREE_CY 130      /* centre row */
#define COPYRIGHT_Y0 156 /* bottom-screen rows holding the copyright (BG2)... */
#define COPYRIGHT_Y1 186
#define COPYRIGHT_DY 9   /* ...moved down to the main screen's last rows, under the menu's buttons */

/* The bottom screen's fade to black (master brightness): 16 with none, 0 all black. */
static uint32_t bottom_light(void) {
    int f = io_get16(bottom_io() + 0x6C);
    return f >> 14 == 2 ? 16 - (uint32_t)SDL_min(f & 31, 16) : 16;
}
static uint32_t lit_by(uint32_t p, uint32_t light) {
    return BLACK | ((p >> 16 & 255) * light / 16) << 16 | ((p >> 8 & 255) * light / 16) << 8 | (p & 255) * light / 16;
}

/* The menu's buttons (TB_SW x TB_SH each, one above the other on the bottom screen) two a row under the logo, left of the
 * pendulum, and ours, System Settings, after them. Each keeps its frame and its middle, where its label is. */
#define TB_SX 48
#define TB_SW 160
#define TB_SH 24
#define TB_X 2
#define TB_Y 103
#define TB_W 94
#define TB_H 21
#define TB_EDGE 6
static int tb_row(int y) { return y < 5 ? y : y < 16 ? y + 2 : y + 3; }
static int tb_col(int x) { return x < TB_EDGE ? x : x < TB_W - TB_EDGE ? x + (TB_SW - TB_W) / 2 : x + TB_SW - TB_W; }

static void title_buttons(Scene sc, uint32_t *main, const uint32_t *bottom) {
    int at[TITLE_ENTRIES], n = 0;
    for (int y = 0; y + TB_SH <= COPYRIGHT_Y0 && n < TITLE_ENTRIES; y++) {
        const uint32_t *row = &bottom[y * SCREEN_W + TB_SX + TB_SW / 4];
        if (*row == BLACK || row[(TB_SH - 1) * SCREEN_W] == BLACK) continue;
        at[n++] = y, y += TB_SH;
    }
    if (!n) return;
    int phase = rt_r16(sc.obj + TITLE_PHASE), lit = phase < TITLE_MENU ? -1 : on_settings ? n : rt_r8(sc.obj + TITLE_CURSOR);
    uint32_t light = bottom_light();
    for (int i = 0; i <= n; i++) {
        int x0 = TB_X + i % 2 * (TB_W + 2), y0 = TB_Y + i / 2 * (TB_H + 1), own = i == n;
        const uint32_t *src = &bottom[at[own ? n - 1 : i] * SCREEN_W + TB_SX];
        for (int y = 0; y < TB_H; y++)
            for (int x = 0; x < TB_W; x++) {
                int sx = tb_col(x); /* ours: the last one's plain sides, in place of its label */
                if (own && x >= TB_EDGE && x < TB_W - TB_EDGE) sx = x < TB_W / 2 ? x : x + TB_SW - TB_W;
                put(&main[(y0 + y) * SCREEN_W + x0 + x], &src[tb_row(y) * SCREEN_W + sx]);
            }
        if (own) {
            const char *name = ui_text_in(ui_game_language(), "Settings");
            ui_draw_text(main, name, x0 + (TB_W - ui_text_width(name)) / 2, y0 + 6, lit_by(0xFFFFFFFFu, light));
            painted(x0, y0, x0 + TB_W, y0 + TB_H);
        }
        if (i == lit) {
            ui_cursor_in(main, SCREEN_W, (UiRect){x0, y0, TB_W, TB_H});
            for (int y = 0; light < 16 && y < TB_H; y++) /* it fades as the rest does */
                for (int x = 0; x < TB_W; x++) {
                    uint32_t *p = &main[(y0 + y) * SCREEN_W + x0 + x];
                    if (SDL_min(SDL_min(x, y), SDL_min(TB_W - 1 - x, TB_H - 1 - y)) < 4) *p = lit_by(*p, light);
                }
        }
        for (int y = 0; !own && y < TB_H; y++) /* a label wider than the middle: its letters over the frame */
            for (int x = 0; x < TB_W; x++) {
                const uint32_t *p = &src[tb_row(y) * SCREEN_W + x + (TB_SW - TB_W) / 2];
                if ((x < TB_EDGE || x >= TB_W - TB_EDGE) && (*p == BLACK || *p == 0xFFFFFFFFu)) put(&main[(y0 + y) * SCREEN_W + x0 + x], p);
            }
        if (phase == TITLE_MENU) add_tap(x0, y0, x0 + TB_W, y0 + TB_H, own ? SS_TAP_MENU : SS_TAP_TOUCH, TB_SX + TB_SW / 2, own ? 0 : at[i] + TB_SH / 2);
    }
}

static void compose_title(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, top, SCREEN_W * SCREEN_H * 4);
    overlay(main, bottom, COPYRIGHT_Y0, COPYRIGHT_Y1, 0, COPYRIGHT_DY);
    Scene sc = current();
    if (sc.kind == SCENE_TITLE && rt_r16(sc.obj + TITLE_PHASE) != TITLE_MENU)
        add_tap(0, 0, SCREEN_W, SCREEN_H, SS_TAP_TOUCH, SCREEN_W / 2, SCREEN_H / 2);
    /* States before the waiting one set the bottom screen up, "Touch to Start" included: no menu yet. */
    if (sc.kind == SCENE_TITLE && rt_r16(sc.obj + TITLE_STATE) < TITLE_WAITING) return;
    if (title_waiting(sc)) {
        uint32_t io = bottom_io();
        if (!(io_get32(io) & OBJ)) return; /* the game's prompt blinks by turning its sprites off */
        /* Follow the bottom screen's fade (master brightness, darken mode). */
        uint16_t mb = io_get16(io + 0x6C);
        int f = (mb >> 14) == 2 ? (mb & 31) : 0;
        if (f > 16) f = 16;
        uint32_t v = 255u * (uint32_t)(16 - f) / 16;
        /* A phone (the virtual pad) without a gamepad connected: the DS's own words, a tap starts. */
        const char *prompt = ui_text_in(ui_game_language(), vpad_enabled() && !SDL_HasGamepad() ? "Touch to Start" : "Press any button to start");
        ui_draw_text(main, prompt, FREE_CX - ui_text_width(prompt) / 2, FREE_CY - 4, BLACK | v << 16 | v << 8 | v);
        return;
    }
    title_buttons(sc, main, bottom);
}

/* Game Settings: top screen, the highlighted option's title and description box; bottom screen, the options
 * (Game Mode, Battle Mode, Movies), SELECT "Defaults" / START "Accept" and the footer. The main screen stacks
 * full-width bands of both: UI Style (draw_style_row), Battle Mode, Movies with the description box under the
 * highlighted one, the buttons with SELECT relabelled, footer. */
typedef struct Band { int screen, y0, h; } Band;
static const Band SET_STYLE = {1, 0, 18}, SET_GAP = {1, 127, 8}, SET_BUTTONS_CLOSE = {1, 143, 17}, SET_MODE = {1, 18, 27}, SET_BATTLE = {1, 58, 27}, SET_MOVIES = {1, 98, 27},
                  SET_DESC = {0, 119, 66}, SET_DESC_SHORT = {0, 119, 65},
                  SET_DESC_MODE = {0, 93, 85}, SET_BUTTONS = {1, 142, 20}, SET_FOOTER = {1, 166, 26};
#define SELECT_BUTTON_X0 16 /* the game's SELECT button (x 16-119 of its row of buttons) */
#define SELECT_BUTTON_X1 120
#define SELECT_LABEL_X0 46 /* the "Defaults" label (x 48-84 of the SELECT button, x 16-119)... */
#define SELECT_LABEL_X1 117
#define SELECT_LABEL_Y0 5  /* ...rows 147-156 of the bottom screen, painted over with... */
#define SELECT_LABEL_Y1 15
#define SELECT_FILL_X 86   /* ...the plain button texture at x 86-115 */
#define SELECT_FILL_W 30

static int put_band(uint32_t *main, int y, Band b, const uint32_t *top, const uint32_t *bottom) {
    cp(&main[y * SCREEN_W], &(b.screen ? bottom : top)[b.y0 * SCREEN_W], (size_t)b.h * SCREEN_W * 4);
    return y + b.h;
}

/* The SELECT button's "Defaults" relabelled "System settings" (the runtime's menu), the button's top at row y of the
 * bottom screen: every layout shows it, and SELECT opens the menu in all of them. */
static void relabel_select(uint32_t *main, int y) {
    for (int r = SELECT_LABEL_Y0; r < SELECT_LABEL_Y1; r++) {
        uint32_t *row = &main[(y + r) * SCREEN_W];
        for (int x = SELECT_LABEL_X0; x < SELECT_LABEL_X1; x++) {
            row[x] = row[SELECT_FILL_X + (x - SELECT_LABEL_X0) % SELECT_FILL_W];
        }
    }
    ui_draw_text(main, ui_text_in(ui_game_language(), "System settings"), SELECT_LABEL_X0 + 2, y + 6, lit_by(UI_WHITE, bottom_light()));
}

/* Game Settings' DS mode named "Touch" on phones (the virtual pad), where it is the one-screen battle UI (battle_ui.c)
 * and, with a second display, the DS's own: the button's label (bottom screen x 141-188, rows 29-36, label x 160-167
 * on the DS), and while the Game Mode row shows DS's description, the heading ("DS" at top x 178-187, rows 69-74) and
 * the description box (text x 119-245, rows 87-177); Classic's description is reworded too (cursor menus). The game's
 * letters are painted over with the backdrop beside them (button: its plain texture left of the label); the heading's and the
 * box's letters and outlines alone, with the backdrop 12 columns left, the granite 8 rows below (its rows 179-186 are
 * free of text). */
#define TOUCH_BTN_X0 141
#define TOUCH_BTN_X1 189
#define TOUCH_BTN_Y0 29
#define TOUCH_BTN_Y1 37
#define TOUCH_BTN_FILL 143 /* x 143-157: plain button left of the label */
#define CLASSIC_BTN_X0 196 /* Classic's button inside its frame (x 192-247), label x 206-235; x 196-204 plain */
#define CLASSIC_BTN_X1 245
#define TOUCH_HEAD_Y0 66
#define TOUCH_HEAD_Y1 78
#define TOUCH_HEAD_X0 150
#define TOUCH_HEAD_X1 250
#define TOUCH_HEAD_CX 183
#define TOUCH_DESC_X0 119
#define TOUCH_DESC_X1 246
#define TOUCH_DESC_Y0 87
#define TOUCH_DESC_Y1 185 /* the last row inside the box (Classic's text runs lower) */
#define TOUCH_MODE_TEXT "Touch mode rebuilds the touch screen for a single screen, with modernized battle buttons for easy use.\nIf your device has a second screen, it works like the original DS mode, with the Touch Screen on it."
#define CLASSIC_MODE_TEXT "Classic mode utilizes the classic cursor menus. Move between options with the digital gamepad."
#define CURSOR_GREEN 0xFFADC618u /* the Game Mode row's cursor frame, (24, 198, 173) */
/* A letter's pixel or its black outline, on the steel and granite (whose own pixels are 57-123; outlines fade to 53, letters to 132). */
static int ink(uint32_t p) {
    int r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;
    return SDL_max(r, SDL_max(g, b)) < 54 || SDL_min(r, g) >= 125;
}
static int bright(uint32_t p) { return (p & 0xFF) >= 190 && ((p >> 8) & 0xFF) >= 190 && ((p >> 16) & 0xFF) >= 110; }

/* Lines of `s` no wider than w, '\n' a blank line between paragraphs, centred on cx from row y, 9 rows apart. */
static void draw_wrapped(uint32_t *screen, const char *s, int cx, int y, int w) {
    char line[256];
    while (*s) {
        int n = 0, cut = 0;
        const char *p = s;
        while (*p && *p != '\n') { /* the longest run of whole words that fits (a word wider than w: cut by letter) */
            int len = 1;
            while ((p[len] & 0xC0) == 0x80) len++;
            if (n + len >= (int)sizeof line) break;
            SDL_memcpy(line + n, p, (size_t)len), line[n + len] = 0;
            if (ui_text_width(line) > w) break;
            n += len, p += len;
            if (*p == ' ' || *p == '\n' || !*p) cut = n;
        }
        if (*p && *p != '\n' && cut) n = cut, p = s + cut; /* back to the last word's end */
        line[n] = 0;
        ui_draw_text(screen, line, cx - ui_text_width(line) / 2, y, 0xFFFFFFFFu);
        y += 9;
        while (*p == ' ') p++;
        if (*p == '\n') p++, y += 5;
        s = p;
    }
}

/* UI Style over the options, which the DS leaves free: rows 2-16, as its SELECT and START buttons below them. Drawn on the
 * bottom screen, so every layout has it; with the scene's fade. */
enum { STYLE_Y = 2, STYLE_H = 15, STYLE_ROWS = 18, STYLE_X = 136, STYLE_X1 = 247 };
uint32_t ss_style_touch(int x, int y) { return !ss_style_row() || y >= STYLE_ROWS ? 0 : x < STYLE_X ? 0 : x < (STYLE_X + STYLE_X1) / 2 ? KEY_L : KEY_R; }
static void draw_style_row(uint32_t *bottom) {
    int lang = ui_game_language(), y = STYLE_Y + 4;
    uint32_t light = bottom_light();
    const char *value = ui_text_in(lang, display_setting_label(SET_UI_STYLE, display_setting_get(SET_UI_STYLE)));
    int on = SDL_GetAtomicInt(&style_shown);
    uint32_t color = on ? UI_WHITE : UI_GREY;
    UiRect box = {STYLE_X, STYLE_Y, STYLE_X1 - STYLE_X, STYLE_H};
    ui_panel(bottom, (UiRect){8, STYLE_Y, 119, STYLE_H}, on ? &UI_BUTTON_LIT : &UI_BUTTON);
    ui_panel(bottom, box, on ? &UI_BUTTON_LIT : &UI_BUTTON);
    if (on) ui_cursor_in(bottom, SCREEN_W, box);
    ui_draw_text(bottom, ui_text_in(lang, "UI Style"), 16, y, color);
    ui_draw_text(bottom, "<", STYLE_X + 7, y, color);
    ui_draw_text(bottom, value, (STYLE_X + STYLE_X1 - ui_text_width(value)) / 2, y, UI_YELLOW);
    ui_draw_text(bottom, ">", STYLE_X1 - 7 - ui_text_width(">"), y, color);
    for (int i = STYLE_Y * SCREEN_W; light < 16 && i < (STYLE_Y + STYLE_H) * SCREEN_W; i++) {
        int x = i % SCREEN_W;
        if ((x >= 8 && x < 127) || (x >= STYLE_X && x < STYLE_X1)) bottom[i] = lit_by(bottom[i], light);
    }
}

/* What UI Style is, with the cursor there: in place of the top screen's page of the game's row, over the plain backdrop
 * the bottom screen has between its rows (SET_GAP); one screen takes the description box alone (SET_DESC). */
static void draw_style_page(uint32_t *top, const uint32_t *bottom) {
    int lang = ui_game_language();
    UiRect r = {16, SET_DESC.y0 + 2, 224, SET_DESC.h - 4};
    const char *name = ui_text_in(lang, "UI Style");
    uint32_t light = bottom_light();
    for (int y = 24; y < SCREEN_H; y++) SDL_memcpy(&top[y * SCREEN_W], &bottom[(SET_GAP.y0 + y % SET_GAP.h) * SCREEN_W], SCREEN_W * 4);
    ui_draw_text(top, name, (SCREEN_W - ui_text_width(name)) / 2, 72, lit_by(UI_WHITE, light));
    ui_panel(top, r, &UI_BAR);
    draw_wrapped(top, ui_text_in(lang, "The look of the game's menus and of this one."), SCREEN_W / 2, r.y + 22, r.w - 16);
    for (int y = r.y; light < 16 && y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++) top[y * SCREEN_W + x] = lit_by(top[y * SCREEN_W + x], light);
}

/* A Game Mode button's label (rows TOUCH_BTN_Y0-Y1, button x x0 to x1) redrawn: painted over from the plain texture at
 * x fill to fill + fill_w - 1 (left of the game's label), the text in the label's own colour (yellow while chosen). */
static void relabel_button(uint32_t *bottom, int x0, int x1, int fill, int fill_w, const char *en) {
    uint32_t color = 0xFFFFFFFFu;
    for (int y = TOUCH_BTN_Y0; y < TOUCH_BTN_Y1; y++)
        for (int x = x0; x < x1; x++)
            if (bright(bottom[y * SCREEN_W + x])) color = bottom[y * SCREEN_W + x] | 0xFF000000u;
    for (int y = TOUCH_BTN_Y0; y < TOUCH_BTN_Y1; y++)
        for (int x = fill + fill_w; x < x1 - 2; x++)
            bottom[y * SCREEN_W + x] = bottom[y * SCREEN_W + fill + (x - fill) % fill_w];
    const char *label = ui_text_in(ui_game_language(), en);
    ui_draw_text(bottom, label, (x0 + x1) / 2 - ui_text_width(label) / 2, TOUCH_BTN_Y0, color);
}

static void relabel_touch(uint32_t *top, uint32_t *bottom, int mode_shown) {
    relabel_button(bottom, TOUCH_BTN_X0, TOUCH_BTN_X1, TOUCH_BTN_FILL, 15, "TOUCH");
    relabel_button(bottom, CLASSIC_BTN_X0, CLASSIC_BTN_X1, CLASSIC_BTN_X0, 9, "CLASSIC"); /* in the same letters */

    if (!mode_shown) return;
    /* The mode described is the one in the cursor's green frame (its left edge, row 30: DS's x 136, Classic's 192). */
    int touch = bottom[30 * SCREEN_W + 137] == CURSOR_GREEN, classic = bottom[30 * SCREEN_W + 193] == CURSOR_GREEN;
    if (!touch && !classic) return;
    if (touch) {
        const char *head = ui_text_in(ui_game_language(), "Touch");
        for (int y = TOUCH_HEAD_Y0; y < TOUCH_HEAD_Y1; y++)
            for (int x = TOUCH_HEAD_X0; x < TOUCH_HEAD_X1; x++)
                if (bright(top[y * SCREEN_W + x])) top[y * SCREEN_W + x] = top[y * SCREEN_W + x - 12]; /* letters on the dark backdrop; filled already */
        ui_draw_text(top, head, TOUCH_HEAD_CX - ui_text_width(head) / 2, TOUCH_HEAD_Y0 + 3, 0xFFFFFFFFu);
    }
    for (int y = TOUCH_DESC_Y0; y <= TOUCH_DESC_Y1; y++) { /* each letter pixel: the nearest granite in its row */
        uint32_t row[SCREEN_W];
        SDL_memcpy(row, &top[y * SCREEN_W], sizeof row);
        for (int x = TOUCH_DESC_X0; x < TOUCH_DESC_X1; x++) {
            if (!ink(row[x])) continue;
            for (int d = 1; d < TOUCH_DESC_X1 - TOUCH_DESC_X0; d++) {
                int l = x - d, r = x + d;
                if (l >= TOUCH_DESC_X0 && !ink(row[l])) { top[y * SCREEN_W + x] = row[l]; break; }
                if (r < TOUCH_DESC_X1 && !ink(row[r])) { top[y * SCREEN_W + x] = row[r]; break; }
            }
        }
    }
    /* From row 96: one screen shows the box from row 89 (SET_DESC_MODE), its edge over the rows below */
    draw_wrapped(top, ui_text_in(ui_game_language(), touch ? TOUCH_MODE_TEXT : CLASSIC_MODE_TEXT),
                 (TOUCH_DESC_X0 + TOUCH_DESC_X1) / 2, TOUCH_DESC_Y0 + 9, TOUCH_DESC_X1 - TOUCH_DESC_X0);
}

/* UI Style's rows are first, in the header's place (18 + 27 + 27 + 66 + 20 + 26, and 8 of backdrop). With the Game Mode
 * row (ss_classic_only off, Android): Game Mode, Battle Mode and Movies with the description under the highlighted one,
 * without the footer (18 + 27 + 27 + 27 + 65 + 20 + 8). Game Mode's description is a taller box (top rows 84-185, its
 * text 94-177 in English) beside a picture of a DS-mode battle: shown from row 93 to 177 between closer rows
 * (18 + 24 + 85 + 24 + 24 + 17). */
static void compose_settings(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    int shown = SDL_GetAtomicInt(&style_shown) ? -1 : rt_r8(sc.obj + SETTINGS_ROW_SHOWN), mode_row = !ss_classic_only();
    Band desc = !mode_row ? SET_DESC : shown == 0 ? SET_DESC_MODE : SET_DESC_SHORT;
    int close = mode_row && shown == 0;
    Band rows[] = {SET_MODE, SET_BATTLE, SET_MOVIES}, buttons = close ? SET_BUTTONS_CLOSE : SET_BUTTONS;
    for (int i = 0; close && i < 3; i++) rows[i].y0 += 2, rows[i].h = 24;
    int y = put_band(main, 0, SET_STYLE, top, bottom);
    if (shown < 0) y = put_band(main, y, desc, top, bottom), painted(0, y - desc.h, SCREEN_W, y);
    if (mode_row) y = put_band(main, y, rows[0], top, bottom);
    if (mode_row && shown == 0) y = put_band(main, y, desc, top, bottom);
    y = put_band(main, y, rows[1], top, bottom);
    if (shown == 1 || (!mode_row && shown == 0)) y = put_band(main, y, desc, top, bottom);
    y = put_band(main, y, rows[2], top, bottom);
    if (shown == 2) y = put_band(main, y, desc, top, bottom);
    if (!close) y = put_band(main, y, SET_GAP, top, bottom);
    add_tap(STYLE_X, 0, (STYLE_X + STYLE_X1) / 2, STYLE_ROWS, SS_TAP_KEYS, KEY_L, 0);
    add_tap((STYLE_X + STYLE_X1) / 2, 0, STYLE_X1, STYLE_ROWS, SS_TAP_KEYS, KEY_R, 0);
    add_tap(SELECT_BUTTON_X0, y, SELECT_BUTTON_X1, y + buttons.h, SS_TAP_MENU, 0, 0);
    y = put_band(main, y, buttons, top, bottom);
    if (!mode_row) put_band(main, y, SET_FOOTER, top, bottom);
}

/* Field menu, Main Menu page (see the top). Top screen: title rows 0-22, party panels 127x47 at x 0, y 24 + 48 n
 * (absent members: no panel), location panel x 128-255, y 136-166 (two text lines, either may be empty), time
 * and gold bar rows 168-190. Bottom screen: icon rows 36-83 and 92-139 (the cursor included), description
 * rows 168-191, backdrop elsewhere. Main screen: cards rows 1-42, icons 44-91 and 92-139, bar 141-163,
 * description 168-191 (as on the bottom screen). Text glyphs: 6 rows (7 with descenders), outlined. */
#define CARD_W 85
#define CARD_H 42
#define BAR_Y 168    /* the bar on the top screen... */
#define BAR_H 23
#define BAR_TO 141   /* ...and on the main screen */
#define BAR_TEXT 8   /* bar rows of the text crops below (glyphs from row 9) */

/* Copies a w x h rectangle between two 256-wide screens, clipped to dst. */
static void blit(uint32_t *dst, int dx, int dy, const uint32_t *src, int sx, int sy, int w, int h) {
    for (int y = 0; y < h; y++) {
        if (dy + y < 0 || dy + y >= SCREEN_H) continue;
        for (int x = 0; x < w; x++) {
            if (dx + x >= 0 && dx + x < SCREEN_W) put(&dst[(dy + y) * SCREEN_W + dx + x], &src[(sy + y) * SCREEN_W + sx + x]);
        }
    }
}

static int green(uint32_t p) { return (p >> 8) & 0xFF; }

/* A member's panel: its top bevel (rows 0-3), but for one row (the stone design's has a dark line) brighter than
 * twice the dark gap over it (row -1), whatever the Window Design (its light and dark rows are placed and spaced
 * unlike the default's in some, nearly alike in the gold and copper ones), the same 40 columns either side; the
 * backdrop where there is none, a gradient across (the stone backdrop's dark lines under a lighter one passed for a
 * bevel: with one member, a ghost card of the backdrop beside Crono's). Relative, so it holds while the menu fades. */
static int panel_at(const uint32_t *top, int x, int py) {
    int gap = green(top[(py - 1) * SCREEN_W + x]), bright = 0;
    for (int y = py; y < py + 4; y++) {
        int g = green(top[y * SCREEN_W + x]), even = 1;
        for (int d = -40; d <= 40; d += 80) even &= x + d >= 0 && x + d < SCREEN_W && abs(green(top[y * SCREEN_W + x + d]) - g) <= 4;
        bright += g > 2 * gap + 4 && even;
    }
    return bright >= 3;
}

/* The colours of the panels' stone and of the buttons (BG palettes 1 and 3) that are neutral grey, but black and
 * white: none in the default Window Design, all of the stone design's (read from palette RAM with the backdrop's). */
static uint32_t design_grey_stone[2 * 2 * 15];
static int design_grey_stones;

/* Text on the panels is white with a black shadow, neutral grey while the menu fades in (the text fades from
 * black, the stone does not): the stone (a dithered blue-grey gradient, lighter at the top) is neutral only in
 * the stone design, whose greys are told apart by their colours. */
static int text_px(uint32_t p) {
    if ((p & 0xFF) != ((p >> 8) & 0xFF) || (p & 0xFF) != ((p >> 16) & 0xFF)) return 0;
    for (int i = 0; i < design_grey_stones; i++) {
        if (design_grey_stone[i] == p) return 0;
    }
    return 1;
}

/* The menus' backdrop: neutral greys (the striped gradient, BG palette 4) in the default Window Design. Another
 * design tints that palette (design 2's is a dark blue-violet), so its colours count too, taken from palette RAM
 * (both engines; entry 0 is transparent): told by grey alone, the Techs page's backdrop under the category was
 * taken for the bar of a tech being used, and the main screen showed the members' lines over the list. */
static uint32_t design_backdrop[2 * 15];
/* All the colours of the panels' stone and the buttons (BG palettes 1-3, both engines: the top screen's panels are in
 * 2), whatever the design. */
static uint32_t design_stone[2 * 3 * 15];

static uint32_t design_colour(int engine, int palette, int i) {
    uint16_t c;
    memcpy(&c, &rt_palette[engine * 0x400 + (palette * 16 + i) * 2], 2);
    uint32_t r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    r = (r << 3) | (r >> 2), g = (g << 3) | (g >> 2), b = (b << 3) | (b >> 2);
    return 0xFF000000u | b << 16 | g << 8 | r;
}

static void read_design_backdrop(void) {
    design_grey_stones = 0;
    for (int e = 0; e < 2; e++) {
        for (int i = 1; i < 16; i++) {
            design_backdrop[e * 15 + i - 1] = design_colour(e, 4, i);
            for (int pal = 1; pal <= 3; pal++) design_stone[(e * 3 + pal - 1) * 15 + i - 1] = design_colour(e, pal, i);
            for (int pal = 1; pal <= 3; pal += 2) {
                uint32_t p = design_colour(e, pal, i), v = p & 0xFF;
                if (p == BLACK || p == 0xFFFFFFFFu || ((p >> 8) & 0xFF) != v || ((p >> 16) & 0xFF) != v) continue;
                design_grey_stone[design_grey_stones++] = p;
            }
        }
    }
}

/* A pixel of a panel's stone (or a button's), of whichever design. */
static int design_stone_px(uint32_t p) {
    for (size_t i = 0; i < SDL_arraysize(design_stone); i++) {
        if (design_stone[i] == p) return 1;
    }
    return 0;
}

/* A pixel of the backdrop itself, of whichever design. */
static int design_backdrop_px(uint32_t p) {
    for (size_t i = 0; i < SDL_arraysize(design_backdrop); i++) {
        if (design_backdrop[i] == p) return 1;
    }
    return 0;
}

/* A pixel of the backdrop (or of text, neutral as the default design's backdrop). */
static int backdrop_px(uint32_t p) {
    return text_px(p) || design_backdrop_px(p);
}

/* Copies the text pixels of a w x h rectangle (see text_px) between two 256-wide screens. */
static void blit_text(uint32_t *dst, int dx, int dy, const uint32_t *src, int sx, int sy, int w, int h) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint32_t *pp = &src[(sy + y) * SCREEN_W + sx + x];
            uint32_t p = *pp;
            if (text_px(p)) put_text(&dst[(dy + y) * SCREEN_W + dx + x], pp);
        }
    }
}

/* The member's panel at (0, py) rebuilt as a card at (cx, cy): its frame, its stone with the text taken out
 * (card row y shows panel row y + 2, so the gradient matches), the portrait, then the text: name and LV on one
 * line over HP and MP. */
static void menu_card(uint32_t *main, const uint32_t *top, int py, int cx, int cy) {
    enum { SX = 34, IN = CARD_W - 8 }; /* the stone shown: panel columns SX.., under the text */
    const uint32_t *stone[IN]; /* the top screen's pixel each column shows */
    for (int y = 4; y < CARD_H - 4; y++) {
        const uint32_t *row = &top[(py + y + 2) * SCREEN_W + SX];
        for (int x = 0; x < IN; x++) { /* a text pixel takes the stone 8 columns left (glyphs are narrower) */
            if (!text_px(row[x])) stone[x] = &row[x];
            else if (x >= 8) stone[x] = stone[x - 8];
            else { /* left of SX is the portrait: the nearest stone 8, 16... columns right, in the dither's phase */
                int k = x + 8;
                while (k + 8 < IN && text_px(row[k])) k += 8;
                stone[x] = &row[k];
            }
        }
        for (int x = 0; x < IN; x++) put(&main[(cy + y) * SCREEN_W + cx + 4 + x], stone[x]);
    }
    blit(main, cx, cy, top, 0, py, CARD_W - 4, 4);                                  /* top edge */
    blit(main, cx + CARD_W - 4, cy, top, 123, py, 4, 4);
    blit(main, cx, cy + CARD_H - 4, top, 0, py + 43, CARD_W - 4, 4);                /* bottom edge */
    blit(main, cx + CARD_W - 4, cy + CARD_H - 4, top, 123, py + 43, 4, 4);
    for (int y = 4; y < CARD_H - 4; y++) {                                            /* sides, row for row */
        blit(main, cx, cy + y, top, 0, py + y + 2, 4, 1);
        blit(main, cx + CARD_W - 4, cy + y, top, 123, py + y + 2, 4, 1);
    }
    blit(main, cx + 3, cy + 4, top, 12, py + 6, 16, 34);       /* portrait, on its own rows */
    blit_text(main, cx + 20, cy + 5, top, 33, py + 9, 32, 7);  /* name */
    blit_text(main, cx + 53, cy + 5, top, 33, py + 21, 28, 7); /* LV n (99 shows as two stars, up to x 60) */
    blit_text(main, cx + 21, cy + 16, top, 61, py + 21, 60, 7); /* HP n/ n */
    blit_text(main, cx + 21, cy + 26, top, 61, py + 31, 60, 7); /* MP n/ n */
}

/* Columns of the outlined text in rows [y0, y0 + h) of the top screen between x0 and x1 (lit glyph pixels: text
 * other than the shadow), with the outline; 0 when there is none. */
static int text_span(const uint32_t *top, int y0, int h, int x0, int x1, int *from) {
    int a = x1, b = x0 - 1;
    for (int y = y0; y < y0 + h; y++) {
        for (int x = x0; x < x1; x++) {
            uint32_t p = top[y * SCREEN_W + x];
            if (text_px(p) && p != BLACK) a = SDL_min(a, x), b = SDL_max(b, x);
        }
    }
    if (b < a) return 0;
    *from = a - 1;
    return b - a + 3;
}

/* The top screen's time and gold bar at row y of the main screen (Main Menu and Save pages): emptied with its own
 * text-free middle (x 95-184: the time ends by x 92, 7 digits of gold start from x 191), then TIME and the time
 * at the left (5 columns apart, as the gold and its G), the location (the panel above the bar, x 128-255 rows
 * 136-167, when there (located): the Save page's empty files have none) between them, the gold at the right. */
static void menu_bar(uint32_t *main, const uint32_t *top, int y, int located) {
    blit(main, 0, y, top, 0, BAR_Y, SCREEN_W, BAR_H);
    for (int x = 4; x < SCREEN_W - 4; x += 90) blit(main, x, y, top, 95, BAR_Y, SDL_min(90, SCREEN_W - 4 - x), BAR_H);
    int ft = 0, fv = 0, fg = 0, ty = BAR_Y + BAR_TEXT + 1;
    int wt = text_span(top, ty, 7, 4, 50, &ft), wv = text_span(top, ty, 7, 50, 128, &fv), wg = text_span(top, ty, 7, 128, 252, &fg);
    blit(main, 6, y + BAR_TEXT, top, ft, BAR_Y + BAR_TEXT, wt, 9);                    /* TIME */
    blit(main, 6 + wt + 3, y + BAR_TEXT, top, fv, BAR_Y + BAR_TEXT, wv, 9);           /* the time */
    blit(main, SCREEN_W - 6 - wg, y + BAR_TEXT, top, fg, BAR_Y + BAR_TEXT, wg, 9);   /* the gold and G */
    if (!located) return;
    int f1 = 0, f2 = 0, w1 = text_span(top, 143, 7, 132, 252, &f1), w2 = text_span(top, 154, 7, 132, 252, &f2);
    /* Between the time and the gold: on one line when it fits, else its two lines one above the other (the bar's
     * 23 rows hold two text rows), each centred, kept off the time and the gold when it can be. */
    int left = 6 + wt + 3 + wv + 4, right = SCREEN_W - 6 - wg - 4;
    int gap = w1 && w2 ? 4 : 0;
    if (w1 + gap + w2 <= right - left) {
        int x = (SCREEN_W - w1 - gap - w2) / 2;
        x = SDL_max(left, SDL_min(x, right - w1 - gap - w2));
        if (w1) blit_text(main, x, y + BAR_TEXT, top, f1, 142, w1, 9); /* the text alone: the bar's stone around it */
        if (w2) blit_text(main, x + w1 + gap, y + BAR_TEXT, top, f2, 153, w2, 9);
        return;
    }
    const int rows[2] = {y + 3, y + 12}, from[2] = {f1, f2}, src[2] = {142, 153}, w[2] = {w1, w2};
    for (int i = 0; i < 2; i++) {
        int x = (SCREEN_W - w[i]) / 2;
        if (w[i] <= right - left) x = SDL_max(left, SDL_min(x, right - w[i]));
        if (w[i]) blit_text(main, x, rows[i], top, from[i], src[i], w[i], 9);
    }
}

static void compose_menu(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);                    /* backdrop, second icon row, description */
    for (int y = 83; y >= 36; y--) cp(&main[(y + 8) * SCREEN_W], &bottom[y * SCREEN_W], SCREEN_W * 4); /* first row */
    cp(&main[36 * SCREEN_W], &bottom[28 * SCREEN_W], 8 * SCREEN_W * 4); /* backdrop where it was */
    for (int i = 0; i < 3; i++) {
        int c = game_party(i); /* by the party: panels told by colour failed in some designs. A slot never filled holds
                                * 0x80, not a character 0-6: a card for it was the bare backdrop (#142) */
        if (c >= 0 && c < 7) menu_card(main, top, 24 + 48 * i, i * CARD_W, 1);
    }
    menu_bar(main, top, BAR_TO, 1); /* always there: panel_at misses the blue design's (two bright lines) */
}

/* Field menu, Equipment page (see the top). Top screen: title rows 0-22, portrait x 8-50 and element rows 31-73,
 * element icon 16x16 at (64, 31), name and HP rows 51-60, LV and MP rows 65-74 (from x 62), stat lines (glyphs) at rows 89, 106, 122, 138, 154,
 * EXP at 177. Bottom screen: members bar rows 0-22, slots 120x28 at x 4, y 36 + 28 n (label and button), the
 * item list while choosing at x 128, y 36 + 28 n (button rows, the cursor framed in cyan), description rows
 * 168-191. Main screen: members 0-22, the two info rows 23-42 (left of them the portrait's eye strip, portrait
 * rows 43-62, and the element icon), stat lines
 * 43-108 (11 rows each), slots 110-165, description. Whole rows are moved where possible: the backdrop is
 * brushed along the rows. */
#define EQ_ROW 28
/* The portrait's rows shown (20 from this one), by character (0 Crono, 1 Marle, 2 Lucca, 3 Robo, 4 Frog, 5 Ayla,
 * 6 Magus): the eyes (Frog's are at the top). */
static const int8_t EYES[7] = {14, 17, 13, 10, 0, 17, 12};
#define EQ_GRID 110

static int cyan(uint32_t p) {
    int r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;
    return g > 2 * r + 60 && b > 2 * r + 60;
}

/* Slot n of the bottom screen at (dx, dy) of the main screen, without the backdrop around it (it is shaded
 * across the screen, darker at the sides): the button (cursor frame included, x 8-119, from row 4) and the
 * label's text (white with a black shadow; grey while fading in, the backdrop stays below 80). */
static void equip_slot(uint32_t *main, const uint32_t *bottom, int n, int dx, int dy) {
    int sy = 36 + EQ_ROW * n;
    blit(main, dx + 4, dy + 4, bottom, 8, sy + 4, 112, EQ_ROW - 4);
    add_tap(dx + 4, dy, dx + 120, dy + EQ_ROW, SS_TAP_TOUCH, 64, sy + 16); /* its middle: at its top edge the game takes the slot above */
    for (int y = 0; y < 7; y++) {
        for (int x = 0; x < 64; x++) {
            const uint32_t *pp = &bottom[(sy + y) * SCREEN_W + 4 + x];
            uint32_t p = *pp;
            if (text_px(p) && ((p & 0xFF) == 0 || (p & 0xFF) >= 80)) put_text(&main[(dy + y) * SCREEN_W + dx + x], pp);
        }
    }
}

static int equip_portrait = -1, equip_portrait_wait; /* the character whose portrait is on screen (-1: unknown) */
static int equip_row; /* choosing: the list row (0-3) the cursor was last seen on */

/* Whether the item list is on the bottom screen: its buttons (blue-grey) across x 200, where the slots leave
 * the backdrop (greys). The page's state leaves EQUIP_PICKING for a few frames while the list scrolls. */
static int equip_list_shown(const uint32_t *bottom) {
    for (int y = 36; y < 36 + 4 * EQ_ROW; y += 4) {
        if (!backdrop_px(bottom[y * SCREEN_W + 200])) return 1;
    }
    return 0;
}

static void compose_equip(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    uint32_t page = rt_r32(sc.obj + MENU_PAGE);
    cp(main, bottom, SCREEN_W * SCREEN_H * 4); /* members bar, the grid's backdrop, description */
    cp(&main[23 * SCREEN_W], &top[51 * SCREEN_W], 10 * SCREEN_W * 4); /* name, HP */
    cp(&main[33 * SCREEN_W], &top[65 * SCREEN_W], 10 * SCREEN_W * 4); /* LV, MP */
    for (int y = 23; y < 43; y++) { /* the portrait's columns: the row's empty end (x 216-255) */
        blit(main, 0, y, main, 216, y, 40, 1);
        blit(main, 40, y, main, 216, y, 22, 1);
    }
    /* The member changes at once on L/R, the portrait only after fading out to black: the strip follows the
     * portrait on screen (or the member, if no black frame came within 30 frames). */
    int member = rt_r8(sc.obj + EQUIP_CHARACTER);
    if (member != equip_portrait) {
        int black = 1;
        for (int y = 31; y < 74 && black; y += 3) {
            for (int x = 8; x < 56 && black; x += 3) black = top[y * SCREEN_W + x] == BLACK;
        }
        if (equip_portrait < 0 || black || ++equip_portrait_wait > 30) equip_portrait = member, equip_portrait_wait = 0;
    }
    int eyes = equip_portrait < 7 ? EYES[equip_portrait] : 12;
    blit(main, 2, 23, top, 11, 31 + eyes, 42, 20); /* a full-size strip of the portrait across the eyes */
    blit(main, 46, 25, top, 64, 31, 16, 16); /* the element icon */
    static const int lines[] = {89, 106, 122, 138, 154, 177};
    for (int i = 0; i < 6; i++) cp(&main[(43 + 11 * i) * SCREEN_W], &top[(lines[i] - 2) * SCREEN_W], 11 * SCREEN_W * 4);
    cp(&main[(EQ_GRID - 1) * SCREEN_W], &top[187 * SCREEN_W], SCREEN_W * 4); /* backdrop down to the grid */
    for (int y = EQ_GRID; y < EQ_GRID + 2 * EQ_ROW; y += 20) { /* the grid's backdrop: clean rows 148-167 */
        cp(&main[y * SCREEN_W], &bottom[148 * SCREEN_W], (size_t)SDL_min(20, EQ_GRID + 2 * EQ_ROW - y) * SCREEN_W * 4);
    }
    int slot = (int)(rt_r32(page + EQUIP_SLOT) & 3);
    if (rt_r32(page + EQUIP_STATE) != EQUIP_PICKING && !equip_list_shown(bottom)) {
        for (int i = 0; i < 4; i++) equip_slot(main, bottom, i, (i & 1) * 128, EQ_GRID + (i >> 1) * EQ_ROW);
        equip_row = 0;
        equip_list_leave();
        return;
    }
    /* Choosing: the slot at the left; the list's two rows around the cursor at the right (its own columns). The
     * cursor is hidden while the list scrolls: the rows stay those it was last on, the items sliding through. */
    equip_slot(main, bottom, slot, 0, EQ_GRID);
    for (int i = 0; i < 4; i++) {
        for (int y = 36 + EQ_ROW * i; y < 36 + EQ_ROW * (i + 1); y++) {
            if (cyan(bottom[y * SCREEN_W + 129]) || cyan(bottom[y * SCREEN_W + 130])) equip_row = i;
        }
    }
    int first = equip_row & ~1;
    blit(main, 128, EQ_GRID, bottom, 128, 36 + EQ_ROW * first, 128, 2 * EQ_ROW);
    /* More than two items: the whole list, scrolled under the finger (equip_list.c; main.c, SS_TAP_LIST). */
    if (equip_list_frame(page, bottom)) equip_list_draw(main);
    add_tap(EQUIP_LIST_X, EQUIP_LIST_TOP, SCREEN_W, EQUIP_LIST_BOTTOM, SS_TAP_LIST, 0, 36 + EQ_ROW * first - EQ_GRID);
}

/* Field menu, Inventory and Techs pages (see the top). Top screen: a member every 56 rows from row 24, name (x 54-97) and
 * HP (x 150-233) at rows 32-41, MP at 46-55. Bottom screen, choosing who uses the item: the item's bar rows
 * 38-63, the member cards from row 72, backdrop rows 23-39. Text is white with a black shadow on a backdrop
 * that stays below 80 (neutral grey while fading in). */
static void blit_light_text(uint32_t *dst, int dx, int dy, const uint32_t *src, int sx, int sy, int w, int h) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint32_t *pp = &src[(sy + y) * SCREEN_W + sx + x];
            uint32_t p = *pp;
            if (text_px(p) && ((p & 0xFF) == 0 || (p & 0xFF) >= 80)) put_text(&dst[(dy + y) * SCREEN_W + dx + x], pp);
        }
    }
}

/* The number an item or tech that heals shows on the top screen, over the member's sprite on its panel (rows py ..
 * py + 55, x 0-53): green (0x00ff7b) with a black shadow right of and under each pixel. */
static int heal_px(uint32_t p) {
    int r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;
    return r < 0x20 && g > 0xe0 && b > 0x60 && b < 0x98;
}

/* The columns of the member's HP or MP (the value before the slash) on the top screen, its line at row: lit text
 * between x 165 and the slash. 0 when there is none. */
static int value_span(const uint32_t *top, int row, int *left, int *right) {
    *left = SCREEN_W, *right = -1;
    for (int x = 165; x < 207; x++) {
        for (int y = row + 2; y < row + 8; y++) {
            uint32_t p = top[y * SCREEN_W + x];
            if (text_px(p) && (p & 0xFF) >= 150) *left = SDL_min(*left, x), *right = x;
        }
    }
    return *right >= 0;
}

/* What the number stands for: the stat that rose last, HP or MP, of any character (it rises some frames before the
 * number shows; Elixirs raise both: HP). The characters' stats, 0x60 bytes each (Crono, Marle, Lucca, Robo, Frog,
 * Ayla, Magus): +2 HP, +6 MP. */
#define STATS GAME_ADDR(0x0207291cu, 0x0207293cu)
static uint16_t stats_seen[7][2];
static int stats_known, heal_mp;

static void watch_heals(void) {
    int hp_up = 0, mp_up = 0;
    for (int c = 0; c < 7; c++) {
        uint16_t hp = (uint16_t)rt_r16(STATS + 0x60u * (uint32_t)c + 2), mp = (uint16_t)rt_r16(STATS + 0x60u * (uint32_t)c + 6);
        hp_up |= stats_known && hp > stats_seen[c][0], mp_up |= stats_known && mp > stats_seen[c][1];
        stats_seen[c][0] = hp, stats_seen[c][1] = mp;
    }
    stats_known = 1;
    if (hp_up) heal_mp = 0;
    else if (mp_up) heal_mp = 1;
}

/* That number, with its shadow, over the member's HP or MP on its line of the main screen (the line's text at row
 * line, columns from at top screen column 150; the top screen's at row value), moving as it does over the sprite,
 * by half as much (the lines are 11 rows apart, the panels 56): for HP it rises from 7 rows below where it rests
 * (panel rows 50-55) to 16 above, falls back and stays a while, the HP it brings, its rest on the HP; for MP it
 * starts 15 rows below that rest and rises 32 until it goes, from the MP. Taken over unhalved, it passed over the
 * others' lines, the MP's never over the MP. The text under it (the lines above as it passes, the value, all of it,
 * where it is on the value's line) is taken out, back to the backdrop (bottom rows 23-39, as compose_targets lays it). */
#define HEAL_REST 52    /* HP: the panel row of the number's middle at rest */
#define HEAL_MP_FROM 67 /* MP: the panel row of its middle where it starts */
#define HEAL_FROM_Y 20  /* the panel rows the number is sought in */
#define HEAL_TO_Y 76
#define HEAL_BAR_H 26   /* the item's bar, main rows 0-25 (compose_targets): no backdrop put over it */
static void heal_number(uint32_t *main, const uint32_t *top, const uint32_t *bottom, int py, int value, int line, int from, int rest) {
    /* sought from panel row HEAL_FROM_Y to HEAL_TO_Y: the MP's starts below its panel, in the next one's rows 0-19,
     * where that one's number never is (HP 30-62, MP 33-70) */
    int x0 = 54, x1 = -1, y0 = SCREEN_H, y1 = -1;
    for (int y = py + HEAL_FROM_Y; y < py + HEAL_TO_Y && y < SCREEN_H; y++) {
        for (int x = 0; x < 54; x++) {
            if (!heal_px(top[y * SCREEN_W + x])) continue;
            x0 = SDL_min(x0, x), x1 = SDL_max(x1, x), y0 = SDL_min(y0, y), y1 = SDL_max(y1, y);
        }
    }
    if (x1 < 0) return;
    int left, right;
    if (!value_span(top, value, &left, &right)) left = right = 204;
    left += from - 150, right += from - 150;
    int mid = (y0 + y1) / 2, dx = right - x1, dy = line + 4 + (mid - (py + rest)) / 2 - mid; /* the motion halved */
    for (int y = SDL_max(y0 + dy, HEAL_BAR_H); y <= y1 + 1 + dy && y < SCREEN_H; y++) { /* the text under it, with its shadow (the bar's left) */
        int hp = y >= line && y < line + 10, xa = hp ? SDL_min(left, x0 + dx) : x0 + dx, xb = hp ? SDL_max(right, x1 + dx) : x1 + dx;
        for (int x = SDL_max(xa, 0); x <= xb + 1 && x < SCREEN_W; x++) put(&main[y * SCREEN_W + x], &bottom[(23 + y % 17) * SCREEN_W + x]);
    }
    for (int y = y0; y <= y1 + 1 && y < SCREEN_H; y++) {
        for (int x = x0; x <= x1 + 1; x++) {
            const uint32_t *pp = &top[y * SCREEN_W + x];
            uint32_t p = *pp;
            int shadow = p == BLACK && x > 0 && y > 0 && (heal_px(top[y * SCREEN_W + x - 1]) || heal_px(top[(y - 1) * SCREEN_W + x]) ||
                                        heal_px(top[(y - 1) * SCREEN_W + x - 1]));
            int ty = y + dy, tx = x + dx;
            if ((heal_px(p) || shadow) && ty >= 0 && ty < SCREEN_H && tx >= 0 && tx < SCREEN_W) put_text(&main[ty * SCREEN_W + tx], pp);
        }
    }
}

/* Choosing who uses an item or tech (Inventory and Techs alike): the item's or tech's bar moved to the top, a
 * line per member under it, the cards as they are. Returns 0 when not choosing. The page's state (8-9 in the
 * Inventory) starts a frame before the cards and ends a frame before they go, so this goes by the bar itself:
 * stone across the middle (x 128) where the lists have backdrop. The Techs list's buttons pass there while it
 * scrolls, under its categories, which leave a black gap at (128, 40) the bar covers. */
static int compose_targets(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    watch_heals();
    if (backdrop_px(bottom[50 * SCREEN_W + 128]) || bottom[40 * SCREEN_W + 128] == BLACK) return 0;
    for (int y = 0; y < 72; y += 17) cp(&main[y * SCREEN_W], &bottom[23 * SCREEN_W], (size_t)SDL_min(17, 72 - y) * SCREEN_W * 4);
    cp(main, &bottom[38 * SCREEN_W], 26 * SCREEN_W * 4); /* the bar */
    for (int i = 0; i < 3; i++) {
        int sy = 56 * i, y = 29 + 11 * i;
        blit_light_text(main, 8, y, top, 54, sy + 32, 44, 10);   /* name */
        blit_light_text(main, 70, y, top, 150, sy + 32, 84, 10); /* HP n/ n */
        blit_light_text(main, 162, y, top, 150, sy + 46, 84, 10); /* MP n/ n */
        if (heal_mp) heal_number(main, top, bottom, sy, sy + 46, y, 162, HEAL_MP_FROM);
        else heal_number(main, top, bottom, sy, sy + 32, y, 70, HEAL_REST);
    }
    return 1;
}

static void compose_items(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    compose_targets(main, top, bottom);
}

/* Techs page, the list: the bottom screen, with the member's HP and MP (top screen, first member's lines) in the
 * empty rows between the category and the list; the tech's name and cost on the top screen are on its row.
 * While the list scrolls its buttons pass through those rows and the categories' (hidden only from row 31 up):
 * the rows are kept from the last frame at rest and put back under the line. At rest: backdrop at x 8 (where
 * the buttons start) under the categories, and the categories' rows as on the frame before (a button coming
 * down into them leaves the rows under them clear), but for the arrow over the list, which bobs. */
#define TECHS_BAND_Y 32
#define TECHS_BAND_H 32
#define TECHS_TABS_H 16
#define TECHS_ARROW_X0 104
#define TECHS_ARROW_X1 152
static uint32_t techs_band[TECHS_BAND_H * SCREEN_W];
static uint32_t techs_tabs_last[TECHS_TABS_H * SCREEN_W];
static int techs_band_kept;

static int techs_tabs_still(const uint32_t *bottom) {
    const uint32_t *tabs = &bottom[TECHS_BAND_Y * SCREEN_W];
    int still = 1;
    for (int y = 0; y < TECHS_TABS_H && still; y++) {
        const uint32_t *a = &tabs[y * SCREEN_W], *b = &techs_tabs_last[y * SCREEN_W];
        still = !memcmp(a, b, TECHS_ARROW_X0 * 4) &&
                !memcmp(a + TECHS_ARROW_X1, b + TECHS_ARROW_X1, (SCREEN_W - TECHS_ARROW_X1) * 4);
    }
    memcpy(techs_tabs_last, tabs, sizeof techs_tabs_last);
    return still;
}

/* Whether the list's buttons are under the band's rows (the backdrop goes from x 8, where they start, below the
 * bar when choosing who uses the tech: the cards start further in). A button scrolling under the category, past
 * (128, 50), is otherwise taken for that bar; the default design's are grey there, another design's are not. */
static int techs_list_shown(const uint32_t *bottom) {
    for (int y = 64; y < 130; y++) {
        if (!design_backdrop_px(bottom[y * SCREEN_W + 8])) return 1;
    }
    return 0;
}

static void compose_techs(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    if (!techs_list_shown(bottom) && compose_targets(main, top, bottom)) return;
    int rest = techs_tabs_still(bottom); /* below, the backdrop alone: a scrolling button's edge is neutral grey in some designs */
    for (int y = TECHS_BAND_Y + TECHS_TABS_H; y < TECHS_BAND_Y + TECHS_BAND_H; y++) rest &= design_backdrop_px(bottom[y * SCREEN_W + 8]);
    if (rest) {
        memcpy(techs_band, &bottom[TECHS_BAND_Y * SCREEN_W], sizeof techs_band);
        techs_band_kept = 1;
    } else if (techs_band_kept) {
        cp(&main[TECHS_BAND_Y * SCREEN_W], techs_band, sizeof techs_band);
    }
    blit_light_text(main, 30, 51, top, 150, 32, 84, 10);  /* HP n/ n */
    blit_light_text(main, 142, 51, top, 150, 46, 84, 10); /* MP n/ n */
}

/* Field menu, Save page (see the top). Top screen: the highlighted file's party as the Main Menu's (cards every 48
 * rows from row 24, x 0-127, LV and HP at card row 20, MP at 31, from x 33), its reserve every 28 rows from row 25
 * (x 128-255, LV and HP at row 3, MP at 14, from x 160), the location and the bar as the Main Menu's. Bottom
 * screen: the files every 48 rows from row 16 (40 rows, x 8-247, the cursor framed in cyan), a used one with its
 * number at x 21-28 rows 15-23 and the members' portraits (16x16 at row 20: three, a gap, the others), backdrop
 * rows 152-167, the description from row 168. Main screen: the files narrowed to x 2-125 from row 4 (a used one's
 * number beside its name, the portraits packed), the highlighted file's members on the right a line each (its
 * portrait, LV and HP, MP), the bar at row 144, the description. Text: white with a black shadow. While a file is
 * confirmed (Yes / No in place of the two others) the main screen shows the bottom screen. */
#define SAVE_FILE_Y 16
#define SAVE_FILE_H 40
#define SAVE_ROW 48
#define SAVE_TO 4
#define SAVE_LINE_H 20
#define SAVE_BAR_TO 144
static const uint8_t SAVE_PORTRAIT_X[7] = {40, 56, 72, 92, 108, 124, 140};

static void save_text(uint32_t *main, int dx, int dy, const uint32_t *top, int sx, int sy, int w) {
    for (int y = 0; y < 9; y++) {
        for (int x = 0; x < w; x++) {
            const uint32_t *pp = &top[(sy + y) * SCREEN_W + sx + x];
            uint32_t p = *pp;
            if (text_px(p) && ((p & 0xFF) == 0 || (p & 0xFF) >= 200)) put_text(&main[(dy + y) * SCREEN_W + dx + x], pp);
        }
    }
}

/* Whether the file at row sy has member k: its portrait's frame (rows 20 and 34, columns 0 and 14 of its place), one
 * light colour all round (white, or tinted by the Window Design: 222,222,206 in some). Not by the panel's colour: it
 * is coloured in most Window Designs (wood, green, blue), and an empty file taken for a used one had its "Empty"
 * covered by the number and portrait blits. */
static int save_portrait(const uint32_t *bottom, int sy, int k) {
    int x0 = SAVE_PORTRAIT_X[k];
    uint32_t c = bottom[(sy + 20) * SCREEN_W + x0] & 0xFFFFFF;
    if ((c & 0xFF) < 180 || (c >> 8 & 0xFF) < 180 || (c >> 16 & 0xFF) < 180) return 0;
    for (int i = 0; i <= 14; i++) {
        if ((bottom[(sy + 20) * SCREEN_W + x0 + i] & 0xFFFFFF) != c || (bottom[(sy + 34) * SCREEN_W + x0 + i] & 0xFFFFFF) != c ||
            (bottom[(sy + 20 + i) * SCREEN_W + x0] & 0xFFFFFF) != c || (bottom[(sy + 20 + i) * SCREEN_W + x0 + 14] & 0xFFFFFF) != c)
            return 0;
    }
    return 1;
}

static int save_shown = -1; /* the row of the file last seen highlighted (the cursor pulses up to near white) */

static void compose_save(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    /* the second file's panel, or the confirmation's backdrop (bluish in some Window Designs, as the files' stone) */
    if (!panel_at(bottom, 60, SAVE_FILE_Y + SAVE_ROW)) {
        save_shown = -1;
        return;
    }
    for (int y = 0; y < SAVE_BAR_TO; y += 16) blit(main, 0, y, bottom, 0, 152, SCREEN_W, SDL_min(16, SAVE_BAR_TO - y));
    for (int i = 0; i < 3; i++) {
        int sy = SAVE_FILE_Y + SAVE_ROW * i, dy = SAVE_TO + SAVE_ROW * i;
        uint32_t c = bottom[(sy + 20) * SCREEN_W + 9];
        int r = c & 0xFF, g = (c >> 8) & 0xFF, b = (c >> 16) & 0xFF;
        if (g > r + 40 && b > r + 40) save_shown = sy;
        blit(main, 2, dy, bottom, 8, sy, 116, SAVE_FILE_H);
        blit(main, 118, dy, bottom, 240, sy, 8, SAVE_FILE_H); /* its right end */
        int used = 0;
        for (int k = 0; k < 7; k++) used |= save_portrait(bottom, sy, k);
        if (!used) continue;
        blit(main, 8, dy + 5, bottom, 160, sy + 5, 24, 31); /* stone over the number's place... */
        blit(main, 15, dy + 5, bottom, 21, sy + 15, 8, 9);  /* ...the number up beside the name */
        for (int k = 0; k < 7; k++) blit(main, 10 + 16 * k, dy + 20, bottom, SAVE_PORTRAIT_X[k], sy + 20, 16, 16);
    }
    for (int k = 0; save_shown >= 0 && k < 7; k++) {
        if (!save_portrait(bottom, save_shown, k)) continue;
        int y = 2 + SAVE_LINE_H * k;
        blit(main, 132, y + 2, bottom, SAVE_PORTRAIT_X[k], save_shown + 20, 16, 16);
        int ty = k < 3 ? 24 + 48 * k + 20 : 25 + 28 * (k - 3) + 3, tx = k < 3 ? 33 : 160;
        save_text(main, 160, y + 1, top, tx, ty, 90);       /* LV, HP */
        save_text(main, 160, y + 11, top, tx, ty + 11, 90); /* MP */
    }
    menu_bar(main, top, SAVE_BAR_TO, panel_at(top, 200, 136)); /* the backdrop's stone is its colours in some designs */
}

/* Extras, the Theater (ov009; see the top). Top screen: the title bar (rows 0-23) over the logo. Bottom screen: the
 * movies, five shown as bands of 28 rows from row 14 with a scroll bar beside them, and the help bar (rows 168-191).
 * Main screen: the title bar, then the whole list scrolling under the finger (extras_list.c) on the backdrop, then the
 * help bar; while the list is not matched yet, the bottom screen as it is. */
#define TITLE_BAR_H 24
#define HELP_BAR_Y 168

#define XL_FIRST_Y 14 /* the game's first band */

/* Rows y0 to y1 - 1 of the main screen: the bottom screen's backdrop, its stripes running across as at its left edge. */
static void extras_backdrop(uint32_t *main, const uint32_t *bottom, int y0, int y1) {
    painted(0, y0, SCREEN_W, y1);
    for (int y = y0; y < y1; y++)
        for (int x = 0; x < SCREEN_W; x++) main[y * SCREEN_W + x] = bottom[y * SCREEN_W + (x & 15)];
}

/* Whether the Extras page composed this frame is drawn as one screen shows it (its list matched); until then the
 * last such frame (or the Extras menu's) stays, a second at most, so the page is never seen first as the game lays
 * it out over two screens (extras_hold). */
static int extras_ready;

static void extras_hold(Scene sc, uint32_t *main, const uint32_t *bottom) {
    static uint32_t last[SCREEN_W * SCREEN_H];
    static int have, held, kind, streak;
    enum { HOLD_MAX = 60, SETTLE = 6 }; /* a page just opened: shown once ready SETTLE frames running (its first
                                          * frames show the list from its top, then at the chosen one) */
    if (sc.kind != kind) kind = sc.kind, streak = 0;
    streak = extras_ready ? SDL_min(streak + 1, SETTLE) : streak;
    if (sc.kind != SCENE_EXTRAS && streak < SETTLE) extras_ready = 0;
    if (sc.kind == SCENE_EXTRAS) {
        memcpy(last, bottom, sizeof last), have = 1, held = 0;
    } else if (extras_ready) {
        memcpy(last, main, sizeof last), have = 1, held = 0;
    } else if (have && held++ < HOLD_MAX) {
        cp(main, last, sizeof last);
    }
}

static void compose_theater(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    enum { Y0 = TITLE_BAR_H, Y1 = TITLE_BAR_H + 5 * 28 };
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    if (!(extras_ready = xl_frame(XL_THEATER, sc.obj, bottom, XL_X, Y0, Y1))) return;
    cp(main, top, SCREEN_W * TITLE_BAR_H * 4);
    extras_backdrop(main, bottom, TITLE_BAR_H, HELP_BAR_Y);
    xl_draw(main);
    add_tap(XL_X, Y0, XL_X + XL_W, Y1, SS_TAP_LIST, 0, XL_FIRST_Y - Y0);
}

/* Extras, the Music Box (see the top). Top screen: the player in rows 126-185 (x 16-239) under the logo: the track's
 * number and title, then the Play / Stop bar (rows 158-183). Main screen: the bar alone at the top (the number and
 * title tell nothing the list does not), the list under it (the Theater's), the help bar. */
#define MUSIC_BAR_Y 158
#define MUSIC_BAR_H 26
#define MUSIC_BAR_TO 2
#define MUSIC_BAR_X0 16
#define MUSIC_BAR_X1 240

static void compose_music(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    enum { Y0 = MUSIC_BAR_TO + MUSIC_BAR_H + 2, Y1 = HELP_BAR_Y - 4 };
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    if (!(extras_ready = xl_frame(XL_MUSIC, sc.obj, bottom, XL_X, Y0, Y1))) return;
    extras_backdrop(main, bottom, 0, HELP_BAR_Y);
    for (int y = 0; y < MUSIC_BAR_H; y++) /* the bar's columns alone, on the bottom screen's backdrop */
        cp(main + (MUSIC_BAR_TO + y) * SCREEN_W + MUSIC_BAR_X0, top + (MUSIC_BAR_Y + y) * SCREEN_W + MUSIC_BAR_X0,
           (MUSIC_BAR_X1 - MUSIC_BAR_X0) * 4);
    xl_draw(main);
    add_tap(XL_X, Y0, XL_X + XL_W, Y1, SS_TAP_LIST, 0, XL_FIRST_Y - Y0);
}

/* Extras, the Art Gallery (see the top). Top screen: the chosen illustration on black. Bottom screen: as the
 * Theater's. Main screen: the list (the titles alone, narrow) from column 4, rows 4-163, the illustration beside it
 * (its box on the top screen: what differs from the corner's colour) made smaller to fit, centred, over the
 * backdrop; the help bar, with a "{Y} Full screen" button over its right end left of the game's B. Y (the key, or
 * that button) shows the top screen alone, and Y, A, B (or a tap anywhere) the list again (extras_full_keys); the D-pad
 * still moves through the illustrations meanwhile. The game slides a new illustration in: while its box changes, the last one that held
 * still stays. */
#define GALLERY_X 4
#define GALLERY_Y0 4
#define EXTRAS_Y_X1 220 /* the Y button ends left of the game's B */
#define EXTRAS_Y_Y0 174 /* its label on the help text's rows (177-183) */

/* The top screen alone while Y has it shown (extras_full_keys): 1, a tap anywhere ending it. */
static int extras_full_shown(uint32_t *main, const uint32_t *top) {
    if (!extras_full) return 0;
    cp(main, top, SCREEN_W * SCREEN_H * 4);
    add_tap(0, 0, SCREEN_W, SCREEN_H, SS_TAP_KEYS, KEY_Y, 0);
    return 1;
}

/* The "{Y} Full screen" button over the help bar's right end. */
static void extras_y_button(uint32_t *main) {
    const char *label = ui_text_in(ui_game_language(), "{Y} Full screen");
    UiRect yb = {0, EXTRAS_Y_Y0, ui_text_width(label) + 8, UI_FONT_H + 6};
    yb.x = EXTRAS_Y_X1 - yb.w;
    painted(yb.x, yb.y, yb.x + yb.w, yb.y + yb.h);
    ui_panel(main, yb, &UI_BUTTON);
    ui_draw_text(main, label, yb.x + 4, yb.y + 3, 0xFFFFFFFFu);
    add_tap(yb.x, yb.y, yb.x + yb.w, yb.y + yb.h, SS_TAP_KEYS, KEY_Y, 0);
}

/* The top screen's box (x0, y0) pw x ph made smaller (never larger) to fit aw x ah into d (stride dw): each pixel the
 * mean of the top pixels it covers; its size in *sw, *sh. */
static void shrink(const uint32_t *top, int x0, int y0, int pw, int ph, int aw, int ah, uint32_t *d, int dw, int *sw, int *sh) {
    int k = SDL_min(256, SDL_min(aw * 256 / pw, ah * 256 / ph)); /* the scale (in 1/256) */
    *sw = SDL_max(1, pw * k / 256), *sh = SDL_max(1, ph * k / 256);
    for (int y = 0; y < *sh; y++)
        for (int x = 0; x < *sw; x++) {
            int sx0 = x0 + x * pw / *sw, sx1 = SDL_max(sx0 + 1, x0 + (x + 1) * pw / *sw);
            int sy0 = y0 + y * ph / *sh, sy1 = SDL_max(sy0 + 1, y0 + (y + 1) * ph / *sh);
            uint32_t sum[4] = {0}, n = 0;
            for (int sy = sy0; sy < sy1; sy++)
                for (int sx = sx0; sx < sx1; sx++, n++)
                    for (int c = 0; c < 4; c++) sum[c] += top[sy * SCREEN_W + sx] >> (c * 8) & 0xFF;
            uint32_t p = 0;
            for (int c = 0; c < 4; c++) p |= (sum[c] / n) << (c * 8);
            d[y * dw + x] = p;
        }
}

static void compose_gallery(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    enum { Y1 = HELP_BAR_Y - 4 };
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    if (!(extras_ready = xl_frame(XL_GALLERY, sc.obj, bottom, GALLERY_X, GALLERY_Y0, Y1))) return;
    if (extras_full_shown(main, top)) return;
    extras_backdrop(main, bottom, 0, HELP_BAR_Y);
    int lw = xl_width();
    xl_draw(main);
    add_tap(GALLERY_X, GALLERY_Y0, GALLERY_X + lw, Y1, SS_TAP_LIST, 0, XL_FIRST_Y - GALLERY_Y0);
    extras_y_button(main);
    /* the illustration's box; while it changes (the game sliding a picture in), the last one that held still */
    static uint32_t shown[SCREEN_W * SCREEN_H];
    static int box[4], still, sw, sh;
    uint32_t bg = top[0];
    int x0 = SCREEN_W, y0 = SCREEN_H, x1 = 0, y1 = 0;
    for (int y = 0; y < SCREEN_H; y++)
        for (int x = 0; x < SCREEN_W; x++)
            if (top[y * SCREEN_W + x] != bg) x0 = SDL_min(x0, x), x1 = SDL_max(x1, x + 1), y0 = SDL_min(y0, y), y1 = SDL_max(y1, y + 1);
    int now[4] = {x0, y0, x1, y1};
    still = memcmp(now, box, sizeof box) ? 0 : still + 1;
    memcpy(box, now, sizeof box);
    int ax = GALLERY_X + lw + 4, aw = SCREEN_W - 4 - ax, ah = Y1 - GALLERY_Y0;
    if (still >= 2 && x1 > x0 && aw >= 16)
        shrink(top, x0, y0, x1 - x0, y1 - y0, aw, ah, shown, SCREEN_W, &sw, &sh);
    else if (x1 <= x0)
        sw = 0; /* none shown */
    if (!sw || sw > aw || sh > ah) return;
    int dx = ax + (aw - sw) / 2, dy = GALLERY_Y0 + (ah - sh) / 2;
    for (int y = 0; y < sh; y++) memcpy(&main[(dy + y) * SCREEN_W + dx], &shown[y * SCREEN_W], (size_t)sw * 4);
}

/* Extras, the Dojo (see the top). Top screen: the title bar, the tech's animation (x 8-151, rows 32-159) with its
 * users, MP and names beside it, its description (rows 168-191). Bottom screen: the tabs (rows 0-27), the techs as
 * bands of 28 rows from row 38 (four shown), the help bar. Main screen: the tabs, the list (narrowed) from column 4
 * under them with the animation made smaller beside it, the description, the help bar with the Y button; Y shows the
 * top screen alone (extras_full_keys). */
#define DOJO_TABS_H 28
#define DOJO_BAR_H 24 /* the tabs' bar; under it to row 27 the list's (a row scrolling out shows there) */
#define DOJO_ANIM_X 8
#define DOJO_ANIM_Y 32
#define DOJO_ANIM_W 144
#define DOJO_ANIM_H 128
#define DOJO_TEXT_Y 168 /* the description, on both screens */
#define DOJO_FIRST_Y 38

static void compose_dojo(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    enum { X0 = 4, Y0 = DOJO_TABS_H, Y1 = Y0 + 4 * 28, TEXT_TO = HELP_BAR_Y - TITLE_BAR_H };
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    if (!(extras_ready = xl_frame(XL_DOJO, sc.obj, bottom, X0, Y0, Y1))) return;
    if (extras_full_shown(main, top)) return;
    extras_backdrop(main, bottom, 0, HELP_BAR_Y);
    cp(main, bottom, SCREEN_W * DOJO_BAR_H * 4);
    cp(main + TEXT_TO * SCREEN_W, top + DOJO_TEXT_Y * SCREEN_W, SCREEN_W * TITLE_BAR_H * 4);
    int lw = xl_width();
    xl_draw(main);
    add_tap(X0, Y0, X0 + lw, Y1, SS_TAP_LIST, 0, DOJO_FIRST_Y - Y0);
    extras_y_button(main);
    static uint32_t anim[SCREEN_W * SCREEN_H];
    int ax = X0 + lw + 4, aw = SCREEN_W - 4 - ax, ah = Y1 - Y0, sw, sh;
    if (aw < 16) return;
    shrink(top, DOJO_ANIM_X, DOJO_ANIM_Y, DOJO_ANIM_W, DOJO_ANIM_H, aw, ah, anim, SCREEN_W, &sw, &sh);
    int dx = ax + (aw - sw) / 2, dy = Y0 + (ah - sh) / 2;
    for (int y = 0; y < sh; y++) memcpy(&main[(dy + y) * SCREEN_W + dx], &anim[y * SCREEN_W], (size_t)sw * 4);
}

/* Extras, the Item Encyclopedia (see the top). Top screen: the title bar, two columns over rows 24-167 (x 0-127: the
 * name's box, rows 24-47, and the effects' box, 48-167; x 128-255: prices and places as lines of text), the
 * description (rows 168-191). Bottom screen: the tabs (rows 0-22), the items as the Dojo's techs, the help bar. Main
 * screen: the tabs; under them on the left the name's and effects' boxes, then the prices and places, each with its
 * rows of text alone (and the row under each: the letters' shadow; the boxes' edges whole), on the right the list
 * (narrowed: icons and names, no numbers); the description over the help bar, with the Y button; Y shows the top
 * screen alone (extras_full_keys). */
#define ITEM_TABS_H 23
#define ITEM_INFO_Y0 TITLE_BAR_H
#define ITEM_INFO_Y1 HELP_BAR_Y
#define ITEM_NAME_Y1 48 /* the name's box ends; the effects' box's edges: 4 rows */
#define ITEM_FIRST_Y 38

/* Whether top row y has text in columns x0..x1 - 1: a pixel near white. */
static int item_text_row(const uint32_t *top, int y, int x0, int x1) {
    for (int x = x0; x < x1; x++) {
        uint32_t p = top[y * SCREEN_W + x];
        if ((p & 0xFF) >= 200 && (p >> 8 & 0xFF) >= 200 && (p >> 16 & 0xFF) >= 200) return 1;
    }
    return 0;
}

/* The top rows shown for columns x0..x1 - 1, at most max: those with text and the row under each, the left column's
 * boxes' edges whole (its bottom edge kept when cut short); how many. */
static int item_info_rows(const uint32_t *top, int x0, int x1, int boxes, int *rows, int max) {
    int n = 0, edge = ITEM_INFO_Y1 - 4;
    for (int y = ITEM_INFO_Y0; y < ITEM_INFO_Y1 && n < max; y++)
        if ((boxes && (y < ITEM_NAME_Y1 + 4 || y >= edge)) || item_text_row(top, y, x0, x1) ||
            (y > ITEM_INFO_Y0 && item_text_row(top, y - 1, x0, x1)))
            rows[n++] = y;
    if (boxes && n == max && rows[n - 1] < edge) /* too many: the edge kept */
        for (int k = 0; k < 4; k++) rows[max - 4 + k] = edge + k;
    return n;
}

static void compose_item_book(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    enum { TOP = ITEM_TABS_H, TEXT_TO = HELP_BAR_Y - TITLE_BAR_H, H = TEXT_TO - TOP, Y0 = TOP + (H - 4 * 28) / 2,
           Y1 = Y0 + 4 * 28, HALF = SCREEN_W / 2 };
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    if (!(extras_ready = xl_frame(XL_ITEMS, sc.obj, bottom, XL_X, Y0, Y1))) return;
    if (extras_full_shown(main, top)) return;
    extras_backdrop(main, bottom, TOP, HELP_BAR_Y);
    int lw = xl_width(), lx = SCREEN_W - 2 - lw, iw = SDL_min(HALF, lx - 2);
    xl_place(lx);
    /* the name's and effects' boxes, then the prices and places, in one column */
    int rows[H], boxes = item_info_rows(top, 0, HALF, 1, rows, H);
    int n = boxes + item_info_rows(top, HALF, SCREEN_W, 0, rows + boxes, H - boxes);
    for (int y = 0; y < n; y++)
        cp(&main[(TOP + y) * SCREEN_W], &top[rows[y] * SCREEN_W + (y < boxes ? 0 : HALF)], (size_t)iw * 4);
    cp(main + TEXT_TO * SCREEN_W, top + ITEM_INFO_Y1 * SCREEN_W, SCREEN_W * TITLE_BAR_H * 4);
    xl_draw(main);
    add_tap(lx, Y0, lx + lw, Y1, SS_TAP_LIST, 0, ITEM_FIRST_Y - Y0);
    extras_y_button(main);
}

/* Extras, the Ending Log (see the top). Top screen: the title bar, the ending's picture (rows 24-151), what it asks
 * for in a box (rows 152-191, its edges 4 rows). Bottom screen: the tabs (rows 0-22), the endings as the Dojo's techs,
 * the help bar. Main screen: the tabs, the list (narrowed) from column 4 under them with the picture made smaller
 * beside it, the box (its inside cut to the rows around its text), the help bar with the Y button; Y shows the top
 * screen alone (extras_full_keys). The Image tab (its picture the top screen's in high resolution) is left out:
 * hidden from the tabs (ending_tabs), passed over by L and R (extras_list.c, rt_ct_ending_tab); while the game shows it, the picture made
 * smaller beside the list, no box. */
#define ENDING_PIC_Y 24
#define ENDING_PIC_H 128
#define ENDING_BOX_Y 152 /* to the screen's end */
#define ENDING_FIRST_Y 38

/* Whether the top screen shows the box (Timing, Notes): its edge's light row 153 across; the Image tab's picture
 * covers the whole screen. */
/* The Ending Log's tabs on the bottom screen: L, Timing, Notes, Image, R, each ENDING_TAB_W wide from column 0. */
#define ENDING_TAB_W 64
#define ENDING_TABS_X 32

/* The tabs without Image (one screen shows no high resolution picture): Timing and Notes each made wider by the
 * Image tab's half, the columns either side of its label repeated, its pixels put with their origins (a tap on one
 * touches the game's). */
static void ending_tabs(uint32_t *main, const uint32_t *bottom) {
    enum { PAD = ENDING_TAB_W / 4, W = ENDING_TAB_W + 2 * PAD };
    for (int t = 0; t < 2; t++) {
        int x0 = ENDING_TABS_X + t * ENDING_TAB_W, l0 = ENDING_TAB_W, l1 = 0; /* its label's columns */
        for (int x = 6; x < ENDING_TAB_W - 6; x++)
            for (int y = 3; y < ITEM_TABS_H - 3; y++) {
                uint32_t q = bottom[y * SCREEN_W + x0 + x];
                int lo = SDL_min(q & 0xFF, SDL_min(q >> 8 & 0xFF, q >> 16 & 0xFF));
                if (lo >= 160 || (q & 0xFFFFFF) == 0) l0 = SDL_min(l0, x), l1 = SDL_max(l1, x + 1);
            }
        if (l0 >= l1) l0 = l1 = ENDING_TAB_W / 2;
        for (int y = 0; y < ITEM_TABS_H; y++)
            for (int x = 0; x < W; x++) {
                int sx = x < l0 ? x : x < l0 + PAD ? l0 - 1 : x < l1 + PAD ? x - PAD : x < l1 + 2 * PAD ? l1 : x - 2 * PAD;
                put(&main[y * SCREEN_W + ENDING_TABS_X + t * W + x], &bottom[y * SCREEN_W + x0 + sx]);
            }
    }
}

static int ending_box_shown(const uint32_t *top) {
    for (int x = 4; x < SCREEN_W - 4; x += 8) {
        uint32_t p = top[(ENDING_BOX_Y + 1) * SCREEN_W + x];
        if ((p & 0xFF) < 190 || (p >> 8 & 0xFF) < 190 || (p >> 16 & 0xFF) < 190) return 0;
    }
    return 1;
}

static void compose_endings(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    enum { X0 = 4, Y0 = ITEM_TABS_H, Y1 = Y0 + 4 * 28, BOX_H = HELP_BAR_Y - Y1, EDGE = 4, INSIDE = BOX_H - 2 * EDGE,
           BOX_IN0 = ENDING_BOX_Y + EDGE, BOX_IN1 = SCREEN_H - EDGE };
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    if (!(extras_ready = xl_frame(XL_ENDINGS, sc.obj, bottom, X0, Y0, Y1))) return;
    if (extras_full_shown(main, top)) return;
    extras_backdrop(main, bottom, Y0, HELP_BAR_Y);
    ending_tabs(main, bottom);
    int lw = xl_width();
    xl_draw(main);
    add_tap(X0, Y0, X0 + lw, Y1, SS_TAP_LIST, 0, ENDING_FIRST_Y - Y0);
    static uint32_t pic[SCREEN_W * SCREEN_H];
    int ax = X0 + lw + 4, aw = SCREEN_W - 4 - ax, sw, sh;
    if (!ending_box_shown(top)) { /* Image: the whole top screen beside the list, no box */
        extras_y_button(main);
        int ah = HELP_BAR_Y - 4 - Y0;
        if (aw < 16) return;
        shrink(top, 0, 0, SCREEN_W, SCREEN_H, aw, ah, pic, SCREEN_W, &sw, &sh);
        int dx = ax + (aw - sw) / 2, dy = Y0 + (ah - sh) / 2;
        for (int y = 0; y < sh; y++) memcpy(&main[(dy + y) * SCREEN_W + dx], &pic[y * SCREEN_W], (size_t)sw * 4);
        return;
    }
    /* the box: its edges, and the inside rows around its text (centred on them) */
    int t0 = BOX_IN1, t1 = BOX_IN0;
    for (int y = BOX_IN0; y < BOX_IN1; y++)
        if (item_text_row(top, y, 0, SCREEN_W)) t0 = SDL_min(t0, y), t1 = SDL_max(t1, y + 1);
    int from = t0 < t1 ? SDL_clamp((t0 + t1 - INSIDE) / 2, BOX_IN0, BOX_IN1 - INSIDE) : BOX_IN0;
    cp(main + Y1 * SCREEN_W, top + ENDING_BOX_Y * SCREEN_W, SCREEN_W * EDGE * 4);
    cp(main + (Y1 + EDGE) * SCREEN_W, top + from * SCREEN_W, SCREEN_W * INSIDE * 4);
    cp(main + (HELP_BAR_Y - EDGE) * SCREEN_W, top + BOX_IN1 * SCREEN_W, SCREEN_W * EDGE * 4);
    extras_y_button(main);
    int ah = Y1 - Y0;
    if (aw < 16) return;
    shrink(top, 0, ENDING_PIC_Y, SCREEN_W, ENDING_PIC_H, aw, ah, pic, SCREEN_W, &sw, &sh);
    int dx = ax + (aw - sw) / 2, dy = Y0 + (ah - sh) / 2;
    for (int y = 0; y < sh; y++) memcpy(&main[(dy + y) * SCREEN_W + dx], &pic[y * SCREEN_W], (size_t)sw * 4);
}

/* Extras, the Treasure Atlas (see the top). Top screen: the title bar, the era's world map (rows 24-167). Bottom
 * screen: the eras' buttons, a map, or an era's maps: its name (rows 0-22), the maps as the Ending Log's (no numbers),
 * the help bar. Main screen: the bottom screen, but for the maps: the name, the list (narrowed) from column 4 under
 * it with the world map made smaller beside it, the help bar with the Y button; Y shows the top screen alone
 * (extras_full_keys), but on a map (no Y button there). */
#define ATLAS_MAP_Y 24
#define ATLAS_MAP_H 144

static void compose_atlas(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    enum { X0 = 4, Y0 = ITEM_TABS_H + 4, Y1 = Y0 + 4 * 28 };
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    int list = xl_frame(XL_ATLAS, sc.obj, bottom, X0, Y0, Y1);
    uint32_t page = rt_r32(sc.obj + 0x19c8u);
    extras_ready = list || page >> 24 != 0x02 || rt_r32(page) != 0x02155054u; /* the maps page waits for its list */
    if (extras_full_shown(main, top)) return;
    if (!list) {
        if (!atlas_map_shown(sc)) extras_y_button(main);
        return;
    }
    extras_backdrop(main, bottom, ITEM_TABS_H, HELP_BAR_Y);
    int lw = xl_width();
    xl_draw(main);
    add_tap(X0, Y0, X0 + lw, Y1, SS_TAP_LIST, 0, ENDING_FIRST_Y - Y0);
    extras_y_button(main);
    static uint32_t map[SCREEN_W * SCREEN_H];
    int ax = X0 + lw + 4, aw = SCREEN_W - 4 - ax, ah = HELP_BAR_Y - 4 - ITEM_TABS_H, sw, sh;
    if (aw < 16) return;
    shrink(top, 0, ATLAS_MAP_Y, SCREEN_W, ATLAS_MAP_H, aw, ah, map, SCREEN_W, &sw, &sh);
    int dx = ax + (aw - sw) / 2, dy = ITEM_TABS_H + (ah - sh) / 2;
    for (int y = 0; y < sh; y++) memcpy(&main[(dy + y) * SCREEN_W + dx], &map[y * SCREEN_W], (size_t)sw * 4);
}

/* Field menu, Party page (see the top). Top screen: title rows 0-23, the party's sprites x 80-175 rows 24-62 on a
 * backdrop of greys up to 33, the tech boxes below. Bottom screen: the cards in two columns every 42 rows (the
 * party's three on the left, so x 0-127 rows 126-167 stays free), the help bar from row 168 (text rows 177-183).
 * The backdrop is greys only (lighter towards the middle); the sprites' greys and outlines count as the sprite
 * next to one of its coloured pixels. */
#define PARTY_SPRITES_X 80
#define PARTY_SPRITES_Y 24
#define PARTY_SPRITES_W 96
#define PARTY_SPRITES_H 39 /* row 63 borders the boxes' bevel */
#define PARTY_SLOT_X 16
#define PARTY_SLOT_Y 126
#define PARTY_HINT_RIGHT 214 /* the help bar's text area ends here (the B button follows) */
#define PARTY_HINT_Y 176

static void compose_party(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    const char *hint = party_techs ? "Y: Party" : "Y: Techs";
    if (party_techs) {
        cp(main, top, SCREEN_W * SCREEN_H * 4);
        ui_draw_text(main, hint, SCREEN_W - 8 - ui_text_width(hint), 8, 0xFFFFFFFFu);
        return;
    }
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    for (int y = 0; y < PARTY_SPRITES_H; y++) {
        for (int x = 0; x < PARTY_SPRITES_W; x++) {
            const uint32_t *q = &top[(PARTY_SPRITES_Y + y) * SCREEN_W + PARTY_SPRITES_X + x];
            int sprite = !backdrop_px(*q) || !backdrop_px(q[-1]) || !backdrop_px(q[1]) || !backdrop_px(q[-SCREEN_W]) ||
                         !backdrop_px(q[SCREEN_W]);
            if (sprite) put_text(&main[(PARTY_SLOT_Y + y) * SCREEN_W + PARTY_SLOT_X + x], q);
        }
    }
    ui_draw_text(main, hint, PARTY_HINT_RIGHT - ui_text_width(hint), PARTY_HINT_Y, 0xFFFFFFFFu);
}

/* Field menu, Settings page (see the top). Bottom screen: tab bar rows 0-31, the four options every 28 rows
 * from row 32 (24 tall), plain backdrop rows 140-147, "Defaults" and the description below. On tab 0 the main
 * screen leaves out Game Mode: the three other options move up a row, the backdrop fills the row freed. */
#define OPTION_Y 32
#define OPTION_H 28
#define OPTIONS_END 144
#define BACKDROP_Y 140
#define OPTIONS_SELECT_Y 146 /* the SELECT button, as relabel_select places it (label rows 151-160) */

static void compose_options(Scene sc, uint32_t *main, const uint32_t *bottom) {
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    add_tap(SELECT_BUTTON_X0, OPTIONS_SELECT_Y, SELECT_BUTTON_X1, OPTIONS_SELECT_Y + SET_BUTTONS.h, SS_TAP_MENU, 0, 0);
    if (rt_r8(rt_r32(sc.obj + MENU_PAGE) + OPTIONS_TAB) != 0 || !ss_classic_only()) return; /* tab 0: without Game Mode */
    blit(main, 0, OPTION_Y, bottom, 0, OPTION_Y + OPTION_H, SCREEN_W, OPTIONS_END - OPTION_Y - OPTION_H);
    for (int y = OPTIONS_END - OPTION_H; y < OPTIONS_END; y++)
        blit(main, 0, y, bottom, 0, BACKDROP_Y + (y - OPTIONS_END + OPTION_H) % (OPTIONS_END - BACKDROP_Y), SCREEN_W, 1);
}

/* Field menu, Bestiary page (see the top). Top screen: title rows 0-23, the monster in x 0-119, the panel from
 * x 120. Bottom screen: tabs rows 0-23, list entries every 28 rows from row 40 (number x 18-47, name from x 78,
 * glyphs from row 49 + 28 n, the cursor framed in cyan from x 16), "Discovered" and the percentage at rows
 * 176-183. Text: white, grey (165) or yellow (the selected known name) with a black shadow; the buttons' bevels
 * are greys below 160. Main screen: tabs, the monster rows 24-133, the list lines 138 + 11 n, the count at 182. */
static int bestiary_text(uint32_t p) {
    int r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;
    return (text_px(p) && (r == 0 || r >= 160))
        || (r > b + 60 && g > b + 40 && !design_stone_px(p)); /* the wood and gold designs' stone is as yellow */
}

static void blit_bestiary_text(uint32_t *main, int dx, int dy, const uint32_t *bottom, int sx, int sy, int w, int h) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint32_t *pp = &bottom[(sy + y) * SCREEN_W + sx + x];
            uint32_t p = *pp;
            if (bestiary_text(p)) put_text(&main[(dy + y) * SCREEN_W + dx + x], pp);
        }
    }
}

/* Arena of the Ages, a monster's page (see the top). Top screen: title rows 0-23, name, wins and HP from x 100 in
 * rows 31-67 and, while it trains, "Gone for training." from row 73, with the element at the right, the sprite left of
 * them standing on row 96, a divider at rows 102-103, five lines from row 113, 16 apart: the stats and the item it was sent
 * with. Bottom screen: buttons 144x40 at x 56, y 12 + 52 n (the cursor's frame their edge, the label
 * in rows 17-23, 68 columns wide at most, centred), the help bar from row 168. Main screen: title, the info from
 * top row 27 at row 24 with the sprite's column (x 0-95) from 14 rows lower, the divider at row 84, the five lines
 * 11 apart under it, the buttons 82x24 in one row at 144 (frame columns 6 and rows 6 each side kept, the label's
 * middle between), the help bar. */
#define ARENA_INFO_Y 27
#define ARENA_SPRITE_W 96
#define ARENA_SPRITE_DY 14
#define ARENA_STATS_AT 84
#define ARENA_LINE_H 11
#define ARENA_BUTTONS_Y 144
#define ARENA_BUTTON_W 82
#define ARENA_BUTTON_H 24

static void compose_arena(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, top, 24 * SCREEN_W * 4);
    cp(&main[24 * SCREEN_W], &top[ARENA_INFO_Y * SCREEN_W], (ARENA_STATS_AT - 24) * SCREEN_W * 4);
    blit(main, 0, 24, top, 0, ARENA_INFO_Y + ARENA_SPRITE_DY, ARENA_SPRITE_W, ARENA_STATS_AT - 24);
    cp(&main[ARENA_STATS_AT * SCREEN_W], &top[102 * SCREEN_W], 2 * SCREEN_W * 4); /* the divider */
    for (int n = 0, y = ARENA_STATS_AT + 2; n < 5; n++, y += ARENA_LINE_H) /* the last one down to the buttons */
        cp(&main[y * SCREEN_W], &top[(111 + 16 * n) * SCREEN_W], (size_t)(n < 4 ? ARENA_LINE_H : ARENA_BUTTONS_Y - y) * SCREEN_W * 4);
    for (int y = 0; y < ARENA_BUTTON_H; y++) /* the backdrop, from over the bottom screen's first button */
        cp(&main[(ARENA_BUTTONS_Y + y) * SCREEN_W], &bottom[y % 8 * SCREEN_W], SCREEN_W * 4);
    cp(&main[168 * SCREEN_W], &bottom[168 * SCREEN_W], (SCREEN_H - 168) * SCREEN_W * 4);
    static const int sy[3] = {0, 13, 34}, h[3] = {6, 12, 6}; /* top frame, the label's rows, bottom frame */
    int mid = ARENA_BUTTON_W - 12, mid_x = 56 + (144 - mid) / 2;
    for (int n = 0; n < 3; n++) {
        int bx = 3 + 84 * n, by0 = 12 + 52 * n;
        for (int k = 0, dy = ARENA_BUTTONS_Y; k < 3; dy += h[k++]) {
            blit(main, bx, dy, bottom, 56, by0 + sy[k], 6, h[k]);
            blit(main, bx + 6, dy, bottom, mid_x, by0 + sy[k], mid, h[k]);
            blit(main, bx + 6 + mid, dy, bottom, 194, by0 + sy[k], 6, h[k]);
        }
    }
}

/* Train Monster (see the top). Top screen: as the monster's page, with the stats' text lines at rows 113 + 16 n
 * and, on the eras page, the item chosen at row 177. Bottom screen: the prompt's two lines in rows 43-59; the
 * items' tab bar rows 0-21, the backdrop to row 39, the rows of items (24 with the cursor's frame) from row 39,
 * 28 apart, the help bar from row 168; the eras (24 rows with the cursor's frame) from row 8, 32 apart. Main
 * screen: the prompt at row 172 under the top screen; the items 25 apart from row 26, then the stats' lines 9
 * apart from row 128; the eras one under the other from row 1, then the stats' lines and the item from row 122. */
#define TRAIN_PROMPT_Y 42
#define TRAIN_PROMPT_H 19
#define TRAIN_PROMPT_AT 172
#define TRAIN_LINE_Y 113
#define TRAIN_LINE_H 9

/* The top screen's stats (and with item, the item chosen) as lines of text TRAIN_LINE_H apart from row y. */
static void train_lines(uint32_t *main, const uint32_t *top, int y, int item) {
    for (int n = 0; n < 4 + item; n++)
        cp(&main[(y + TRAIN_LINE_H * n) * SCREEN_W], &top[(TRAIN_LINE_Y - 1 + 16 * n) * SCREEN_W],
               TRAIN_LINE_H * SCREEN_W * 4);
}

static void compose_train(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, top, SCREEN_W * SCREEN_H * 4);
    cp(&main[TRAIN_PROMPT_AT * SCREEN_W], &bottom[TRAIN_PROMPT_Y * SCREEN_W], TRAIN_PROMPT_H * SCREEN_W * 4);
}

static void compose_train_items(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    for (int y = 24; y < 128; y += 12) /* the backdrop under the tab bar, over the rows' old places */
        cp(&main[y * SCREEN_W], &bottom[24 * SCREEN_W], (size_t)SDL_min(12, 128 - y) * SCREEN_W * 4);
    for (int n = 0; n < 4; n++)
        cp(&main[(26 + 25 * n) * SCREEN_W], &bottom[(39 + 28 * n) * SCREEN_W], 24 * SCREEN_W * 4);
    train_lines(main, top, 128, 0);
}

static void compose_train_era(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    for (int n = 0; n < 5; n++)
        cp(&main[(1 + 24 * n) * SCREEN_W], &bottom[(8 + 32 * n) * SCREEN_W], 24 * SCREEN_W * 4);
    train_lines(main, top, 122, 1);
}

/* The Arena's shop (see the top). Top screen: title and monster rows 0-101 (the divider at row 102), nothing under
 * them. Bottom screen: Buy / Sell rows 0-23, the funds rows 40-63, the help bar from row 168. Main screen: the top
 * screen's rows 0-101, then Buy / Sell and the funds (bottom rows 0-65), then the bottom screen. */
#define ARENA_SHOP_TOP_H 102

static void compose_arena_shop(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, bottom, SCREEN_W * SCREEN_H * 4);
    if (!rt_r8(sc.obj + ARENA_SHOP_BUY)) return; /* a category's items */
    cp(main, top, ARENA_SHOP_TOP_H * SCREEN_W * 4);
    cp(&main[ARENA_SHOP_TOP_H * SCREEN_W], bottom, (168 - ARENA_SHOP_TOP_H) * SCREEN_W * 4);
}

/* The Arena's battle (see the top). Top screen: the Pit rows 0-127 (the monsters on their pads within rows 28-103),
 * the text box rows 128-191 (its lines in rows 137-165). Bottom screen: the panels rows 0-31 and the moves rows
 * 32-46, the backdrop rows 47-55, the items 116x24 at x 8 + 124 c, y 56 + 28 r (column c, row r; the cursor's frame
 * their edge, the label's text in rows 9-16 from column 8, the count's ending at column 107), the help bar rows
 * 168-191 (its text in rows 176-183). Main screen: the panels and moves, the Pit's rows 28-103 at row 47, the
 * items 62x14 at x 1 + 64 r, y 123 + 14 c (frame rows 0-1 and 22-23, label rows 6-15, columns 0-55 and the
 * frame's last 6), then from row 151 the text box (frame rows 0-5, lines 137-165, frame rows 186-191) while it has
 * text, else the help bar with the chosen item's count at its right end. */
#define AB_HEAD_H 47
#define AB_PIT_Y 28
#define AB_PIT_H 76
#define AB_ITEMS_AT (AB_HEAD_H + AB_PIT_H)
#define AB_ITEM_W 62
#define AB_ITEM_H 14
#define AB_TEXT_AT (AB_ITEMS_AT + 2 * AB_ITEM_H)
#define AB_WHITE 0xFFFFFFFFu

static int arena_item = -1; /* the item the cursor was last seen on (c * 4 + r; its frame pulses) */

/* Whether rows [y0, y1) of a screen between columns x0 and x1 have white text. */
static int has_text(const uint32_t *px, int x0, int x1, int y0, int y1) {
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            if (px[y * SCREEN_W + x] == AB_WHITE) return 1;
        }
    }
    return 0;
}

static void compose_arena_battle(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, bottom, AB_HEAD_H * SCREEN_W * 4);
    cp(&main[AB_HEAD_H * SCREEN_W], &top[AB_PIT_Y * SCREEN_W], AB_PIT_H * SCREEN_W * 4);
    for (int y = AB_ITEMS_AT; y < AB_TEXT_AT; y++) /* the backdrop under the items */
        cp(&main[y * SCREEN_W], &bottom[(48 + (y - AB_ITEMS_AT) % 8) * SCREEN_W], SCREEN_W * 4);
    static const int sy[3] = {0, 6, 22}, h[3] = {2, 10, 2}; /* top frame, the label's rows, bottom frame */
    for (int c = 0; c < 2; c++) {
        for (int r = 0; r < 4; r++) {
            int bx = 8 + 124 * c, by = 56 + 28 * r, dx = 1 + 64 * r, dy = AB_ITEMS_AT + AB_ITEM_H * c;
            if (cyan(bottom[(by + 1) * SCREEN_W + bx + 2])) arena_item = c * 4 + r;
            for (int k = 0, y = dy; k < 3; y += h[k++]) {
                blit(main, dx, y, bottom, bx, by + sy[k], AB_ITEM_W - 6, h[k]);
                blit(main, dx + AB_ITEM_W - 6, y, bottom, bx + 110, by + sy[k], 6, h[k]);
            }
        }
    }
    int box = has_text(top, 16, 240, 137, 166), help = has_text(bottom, 8, 248, 174, 186);
    SDL_SetAtomicInt(&arena_choosing, help);
    int at = AB_TEXT_AT;
    if (box || !help) { /* the text box, its frame and lines */
        cp(&main[at * SCREEN_W], &top[128 * SCREEN_W], 6 * SCREEN_W * 4);
        cp(&main[(at + 6) * SCREEN_W], &top[137 * SCREEN_W], 29 * SCREEN_W * 4);
        cp(&main[(at + 35) * SCREEN_W], &top[186 * SCREEN_W], 6 * SCREEN_W * 4);
        return;
    }
    for (int y = at; y < 168; y++) /* the backdrop over the help bar */
        cp(&main[y * SCREEN_W], &bottom[(48 + (y - at) % 8) * SCREEN_W], SCREEN_W * 4);
    cp(&main[168 * SCREEN_W], &bottom[168 * SCREEN_W], (SCREEN_H - 168) * SCREEN_W * 4);
    if (arena_item < 0) return;
    /* The count (its text and shadow, right-aligned at column 107 of the button) at the bar's right end, on the
     * description's line, where the description does not reach. */
    int bx = 8 + 124 * (arena_item / 4), by = 56 + 28 * (arena_item % 4), to = 240 - 107;
    if (has_text(bottom, 96 + to - 8, 248, 174, 186)) return;
    for (int y = 9; y <= 16; y++) {
        for (int x = 96; x <= 107; x++) {
            const uint32_t *pp = &bottom[(by + y) * SCREEN_W + bx + x];
            uint32_t p = *pp;
            if (p == AB_WHITE || p == BLACK) put_text(&main[(167 + y) * SCREEN_W + x + to], pp);
        }
    }
}

/* After an Arena battle (see the top). Top screen: the spotlight in rows 68-139 on black. Bottom screen: the
 * backdrop rows 0-19, the prize's box rows 20-99, the button rows 112-151 (its frame rows 112-116 and 147-151, its
 * label and the A icon within rows 122-141). Main screen: the spotlight (top rows 67-140) at the top, then on the
 * backdrop the box from row 78 and the button, its empty rows left out, from row 162. */
#define RESULT_SPOT_Y 67
#define RESULT_SPOT_H 74
#define RESULT_BOX_AT 78
#define RESULT_BUTTON_AT 162

/* A letter of the credits: light and nearly neutral (the gears behind them are dark blue). */
static int credits_px(uint32_t p) {
    int r = p & 0xFF, g = p >> 8 & 0xFF, b = p >> 16 & 0xFF;
    int lo = r < g ? (r < b ? r : b) : (g < b ? g : b), hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
    return lo >= 0x70 && hi - lo < 0x40;
}

/* Staff credits: the top screen darkened to 5/8, with the names of the bottom screen over it (its gears left out),
 * each letter outlined in black so it reads on light artwork. */
static void compose_credits(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint32_t p = top[i];
        main[i] = BLACK | ((p & 0xFF) * 5 / 8) | (((p >> 8 & 0xFF) * 5 / 8) << 8) | (((p >> 16 & 0xFF) * 5 / 8) << 16);
    }
    for (int y = 0; y < SCREEN_H; y++) {
        for (int x = 0; x < SCREEN_W; x++) {
            if (!credits_px(bottom[y * SCREEN_W + x])) continue;
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    int yy = y + dy, xx = x + dx;
                    if (yy >= 0 && yy < SCREEN_H && xx >= 0 && xx < SCREEN_W && !credits_px(bottom[yy * SCREEN_W + xx]))
                        main[yy * SCREEN_W + xx] = BLACK;
                }
            }
        }
    }
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        if (credits_px(bottom[i])) put(&main[i], &bottom[i]);
    }
}

static void compose_arena_result(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    cp(main, &top[RESULT_SPOT_Y * SCREEN_W], RESULT_SPOT_H * SCREEN_W * 4);
    for (int y = RESULT_SPOT_H; y < SCREEN_H; y++) cp(&main[y * SCREEN_W], &bottom[(y % 20) * SCREEN_W], SCREEN_W * 4);
    cp(&main[RESULT_BOX_AT * SCREEN_W], &bottom[20 * SCREEN_W], 80 * SCREEN_W * 4);
    static const int sy[3] = {112, 122, 147}, h[3] = {5, 20, 5}; /* top frame, label and icon, bottom frame */
    for (int k = 0, y = RESULT_BUTTON_AT; k < 3; y += h[k++])
        cp(&main[y * SCREEN_W], &bottom[sy[k] * SCREEN_W], (size_t)h[k] * SCREEN_W * 4);
}

/* The panel's text packed into two columns over its granite, from rows 24 to BESTIARY_LIST_Y - 1, the list of four
 * under it (x 120-255), the monster in the full height beside them. A panel line of text: glyph rows c - 6..c + 4
 * of the top screen (c: the line's centre). */
enum { BESTIARY_LIST_Y = 104, BESTIARY_LINE = 11, BESTIARY_ROW = 22 };

/* The columns x0..x1 - 1 of the top screen's line at centre c holding the panel's text: *a.. *b - 1, 0 if none. */
static int bestiary_span(const uint32_t *top, int c, int x0, int x1, int *a, int *b) {
    *a = x1, *b = x0;
    for (int y = c - 6; y < c + 5; y++)
        for (int x = x0; x < x1; x++)
            if (bestiary_text(top[y * SCREEN_W + x])) *a = SDL_min(*a, x), *b = SDL_max(*b, x + 1);
    return *a < *b;
}

/* The text of the top screen's line at centre c, columns x0..x1 - 1, put with its right end at column rx (its left
 * end no further left than lx), on main row y. */
static void bestiary_right(uint32_t *main, int lx, int rx, int y, const uint32_t *top, int c, int x0, int x1) {
    int a, b;
    if (!bestiary_span(top, c, x0, x1, &a, &b)) return;
    int w = SDL_min(b - a, rx - lx);
    blit_bestiary_text(main, rx - w, y, top, b - w, c - 6, w, BESTIARY_LINE);
}

/* The bottom screen's tab chosen: 0 Attributes, 1 Elements, 2 Techs, the one whose icon (x c - 12..c + 11, rows 2-21,
 * c 120, 160, 200) is drawn white. */
static int bestiary_tab(const uint32_t *bottom) {
    int best = 0, most = -1;
    for (int t = 0; t < 3; t++) {
        int n = 0, c = 120 + 40 * t;
        for (int y = 2; y < 22; y++)
            for (int x = c - 12; x < c + 12; x++) {
                uint32_t p = bottom[y * SCREEN_W + x];
                n += (p & 0xFF) >= 200 && ((p >> 8) & 0xFF) >= 200 && ((p >> 16) & 0xFF) >= 200;
            }
        if (n > most) most = n, best = t;
    }
    return best;
}

/* A pixel of the panel's text or of an element's icon: anything not of its stone, the design's palette (told by
 * colour, a green or wood stone passed for icons and the boxes' granite was nowhere to be found). */
static int bestiary_ink(uint32_t p) { return bestiary_text(p) || !design_stone_px(p); } /* white and black: stone in some */

/* The top screen's panel: a box x 121-254, rows 24-190, its frame 4 wide (rows 24-27 and 187-190, columns 121-124
 * and 251-254), its granite inside darkening downwards. */
enum { BP_X0 = 121, BP_X1 = 255, BP_Y0 = 24, BP_Y1 = 191, BP_F = 4 };

/* The panel's pixel at (x, y) with its text and icons taken out: in its column, the run of text or icon it is in
 * replaced by the granite as many rows below or above it (a block moved whole keeps the granite's grain; a row of
 * icons can be clear nowhere across). */
static const uint32_t *bestiary_granite(const uint32_t *top, int x, int y) {
    enum { G0 = BP_Y0 + BP_F, G1 = BP_Y1 - BP_F };
    if (!bestiary_ink(top[y * SCREEN_W + x])) return &top[y * SCREEN_W + x];
    int r0 = y, r1 = y + 1;
    while (r0 > G0 && bestiary_ink(top[(r0 - 1) * SCREEN_W + x])) r0--;
    while (r1 < G1 && bestiary_ink(top[r1 * SCREEN_W + x])) r1++;
    for (int k = 1; k * (r1 - r0) < G1 - G0; k++)
        for (int s = 1; s >= -1; s -= 2) {
            int v = y + s * k * (r1 - r0);
            if (v >= G0 && v < G1 && !bestiary_ink(top[v * SCREEN_W + x])) return &top[v * SCREEN_W + x];
        }
    return &top[y * SCREEN_W + x];
}

/* A box like the panel at main's x0..x1 - 1, rows y0..y1 - 1: its top and its sides from the panel's, its granite
 * clear of text, its last BP_F rows the panel's bottom. */
static void bestiary_box(uint32_t *main, const uint32_t *top, int x0, int x1, int y0, int y1) {
    int iw = BP_X1 - BP_X0 - 2 * BP_F;
    for (int y = y0; y < y1; y++) {
        int sy = y >= y1 - BP_F ? BP_Y1 - (y1 - y) : SDL_min(BP_Y0 + (y - y0), BP_Y1 - BP_F - 1);
        for (int x = x0; x < x1; x++) {
            int sx = x < x0 + BP_F ? BP_X0 + (x - x0) : x >= x1 - BP_F ? BP_X1 - (x1 - x)
                   : BP_X0 + BP_F + (x - x0 - BP_F) % iw;
            const uint32_t *p = y < y0 + BP_F || y >= y1 - BP_F || x < x0 + BP_F || x >= x1 - BP_F
                ? &top[sy * SCREEN_W + sx] : bestiary_granite(top, sx, sy);
            put_text(&main[y * SCREEN_W + x], p);
        }
    }
}

/* The n sizes at v made smaller by `over` in all, the widest first, none below its floor in lo. Returns
 * what is left of `over`. */
static int bestiary_squeeze(int *v, const int *lo, int n, int over) {
    for (; over > 0; over--) {
        int w = -1;
        for (int i = 0; i < n; i++)
            if (v[i] > lo[i] && (w < 0 || v[i] - lo[i] > v[w] - lo[w])) w = i;
        if (w < 0) break;
        v[w]--;
    }
    return SDL_max(over, 0);
}

/* Elements and Techs: their lines (any number, an icon's line taller) found down the top screen's panel (a blank row
 * between lines), put in their order BESTIARY_LINE rows apart (an icon's line more) in two boxes like the panel side
 * by side across the top (the first half by height in the left one, its last line moved to the right one if too tall),
 * a box's lines closer together if too tall for it, a line too wide for its box closed up at its gaps, the widest
 * first (a label and its value, then its words), then moved left over its indent; the boxes always down to the list (a
 * list scrolled under shorter ones showed between), the monster under them beside the list, which stays in its place. */
static void bestiary_reflow(uint32_t *main, const uint32_t *top) {
    enum { X0 = BP_X0 + BP_F, X1 = BP_X1 - BP_F, Y0 = BP_Y0 + BP_F, Y1 = BP_Y1 - BP_F, BOX = SCREEN_W / 2,
           IN = BOX - 2 * BP_F - 2, TOP = BP_Y0 + BP_F + 1, MAXL = 24 };
    int ly[MAXL], lh[MAXL], adv[MAXL], n = 0, total = 0; /* a line's first row, its rows, the rows to the next line */
    for (int y = Y0; y < Y1 && n < MAXL;) {
        int ink = 0;
        for (int x = X0; x < X1 && !ink; x++) ink = bestiary_ink(top[y * SCREEN_W + x]);
        if (!ink) { y++; continue; }
        int y1 = y;
        for (; y1 < Y1; y1++) {
            int any = 0;
            for (int x = X0; x < X1 && !any; x++) any = bestiary_ink(top[y1 * SCREEN_W + x]);
            if (!any) break;
        }
        /* a run shorter than a line of text (its glyphs 7 rows) right against another is part of an icon's line (rows
         * of an icon without colour): joined */
        if (n && y - (ly[n - 1] + lh[n - 1]) <= 1 && (lh[n - 1] < 5 || y1 - y < 5)) lh[n - 1] = y1 - ly[n - 1];
        else ly[n] = y, lh[n] = y1 - y, n++;
        y = y1;
    }
    for (int k = 0; k < n; k++) total += adv[k] = SDL_max(lh[k] + 4, BESTIARY_LINE);
    int split = 0, h = 0, box_end = BESTIARY_LIST_Y, room = box_end - BP_F - TOP;
    while (split < n && h * 2 < total) h += adv[split++];
    if (split && h - (adv[split - 1] - lh[split - 1]) > room && total - h + adv[split - 1] < h) split--;
    for (int c = 0; c < 2; c++) {
        int k0 = c ? split : 0, k1 = c ? n : split, rows = 0;
        if (k0 == k1) continue;
        for (int k = k0; k < k1 - 1; k++) rows += adv[k];
        bestiary_squeeze(adv + k0, lh + k0, k1 - k0 - 1, rows + lh[k1 - 1] - room);
    }
    /* the monster (its rows with colour, x 0-119) centred under the boxes, one too tall for them its bottom at the
     * screen's (Lavos's eye, not its spikes); the cut-off rows its backdrop's */
    int m0 = SCREEN_H, m1 = 24;
    for (int y = 24; y < SCREEN_H; y++)
        for (int x = 0; x < 120; x++) {
            uint32_t p = top[y * SCREEN_W + x];
            if (((p & 0xFF) != ((p >> 8) & 0xFF) || (p & 0xFF) != ((p >> 16) & 0xFF)) && !design_backdrop_px(p)) {
                m0 = SDL_min(m0, y), m1 = y + 1; /* not the backdrop: tinted in most designs */
                break;
            }
        }
    int shift = m0 >= m1 ? box_end - 24 : m1 - m0 > SCREEN_H - box_end ? SCREEN_H - m1
              : box_end + (SCREEN_H - box_end - (m1 - m0)) / 2 - m0;
    for (int y = SCREEN_H - 1; y >= box_end; y--) {
        int sy = y - shift;
        if (sy < 24 || sy >= SCREEN_H) sy = 24 + ((sy - 24) % 12 + 12) % 12;
        blit(main, 0, y, top, 0, sy, 120, 1);
    }
    bestiary_box(main, top, 0, BOX, 24, box_end);
    bestiary_box(main, top, BOX, SCREEN_W, 24, box_end);
    for (int k = 0, y = TOP; k < n; y += adv[k], k++) {
        if (k == split) y = TOP;
        enum { GAP = 2, GAPS = (X1 - X0) / GAP }; /* narrower gaps are in letters, and are kept */
        int a = X1, b = X0, gaps = 0, run = 0, at[GAPS], was[GAPS], gap[GAPS], lo[GAPS]; /* at: where a gap ends */
        for (int x = X0; x < X1; x++) {
            int ink = 0;
            for (int r = 0; r < lh[k] && !ink; r++) ink = bestiary_ink(top[(ly[k] + r) * SCREEN_W + x]);
            if (ink) {
                if (b > a && run > GAP) at[gaps] = x, was[gaps] = gap[gaps] = run, lo[gaps++] = GAP;
                a = SDL_min(a, x), b = x + 1, run = 0;
            } else run++;
        }
        int over = bestiary_squeeze(gap, lo, gaps, (b - X0) - IN);
        int tx = (k < split ? 0 : BOX) + BP_F + 1 + a - X0 - SDL_min(over, a - X0 + 1);
        for (int x = a, g = 0; x < b; x++, tx++) {
            if (g < gaps && x == at[g]) tx -= was[g] - gap[g], g++;
            for (int r = 0; r < lh[k] && y + r < box_end - BP_F; r++) {
                const uint32_t *pp = &top[(ly[k] + r) * SCREEN_W + x];
                if (bestiary_ink(*pp) && tx < (k < split ? BOX : SCREEN_W) - BP_F)
                    put_text(&main[(y + r) * SCREEN_W + tx], pp);
            }
        }
    }
}

/* Attributes: the panel's lines at known places, packed in two columns at the right. Top screen's panel: lines
 * centred on rows 33 (No., BOSS), 45 (name), 61, 73, 85 (HP, Defense, Magic Defense), 97, 109, 121 (EXP, TP, G),
 * 137 and 151 (Treasure: and its item), 165 and 179 (Charm: and its item); the labels from x 124, the values
 * right-aligned to x 245; its granite clear of text at x 190-249, rows 136-147. */
static void bestiary_stats(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    enum { PL = 124, PR = 250, MID = 208, SPLIT = 192, /* labels (with their shadow) end before SPLIT, values start after */
           GX = 190, GY = 136, GW = 60, GH = 12 };
    for (int y = 28; y < BESTIARY_LIST_Y; y++) /* the panel's granite, its text taken out */
        for (int x = PL; x < PR; x++) main[y * SCREEN_W + x] = top[(GY + (y - 28) % GH) * SCREEN_W + GX + (x - PL) % GW];
    int y = 27;
    blit_bestiary_text(main, PL, y, top, PL, 27, PR - PL, BESTIARY_LINE); /* No. and BOSS */
    blit_bestiary_text(main, PL, y += BESTIARY_LINE, top, PL, 39, PR - PL, BESTIARY_LINE); /* the name */
    { /* the share discovered (the bottom screen's "n %", rows 176-183 at x 176-211) at the name's right */
        int a, b, end = bestiary_span(top, 45, PL, PR, &a, &b) ? b : PL;
        bestiary_right(main, end + 6, PR - 2, y, bottom, 182, 176, 212);
    }
    for (int k = 0; k < 3; k++) { /* HP | EXP, Defense | TP, Magic Defense | G */
        int cl = 61 + 12 * k, cr = 97 + 12 * k, a, b;
        y += BESTIARY_LINE;
        int lw = bestiary_span(top, cl, PL, SPLIT, &a, &b) ? b - PL : 0; /* the label's end */
        bestiary_right(main, PL + lw + 2, MID - 4, y, top, cl, SPLIT, PR);
        blit_bestiary_text(main, PL, y, top, PL, cl - 6, lw, BESTIARY_LINE);
        lw = bestiary_span(top, cr, PL, SPLIT, &a, &b) ? b - PL : 0;
        blit_bestiary_text(main, MID, y, top, PL, cr - 6, lw, BESTIARY_LINE);
        bestiary_right(main, MID + lw + 2, PR - 2, y, top, cr, SPLIT, PR);
    }
    for (int k = 0; k < 2; k++) { /* Treasure: and Charm:, each with its item on its line */
        int cl = 137 + 28 * k, a, b;
        y += BESTIARY_LINE;
        int lw = bestiary_span(top, cl, PL, PR, &a, &b) ? b - PL : 0;
        blit_bestiary_text(main, PL, y, top, PL, cl - 6, lw, BESTIARY_LINE);
        bestiary_right(main, PL + lw + 4, PR - 2, y, top, cl + 14, PL, PR);
    }
}

static void bestiary_list(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    /* The list under the panel: the whole list drawn from the game's data (extras_list.c), scrolled under the finger,
     * its buttons narrowed to the panel's width; until it is read, the game's four buttons (bands of 28 rows from row
     * 40) BESTIARY_ROW rows tall: the number's cell (x 16-47), the name (x 76-179), the button's end (x 200-207). */
    /* The bottom screen's back button (x 224-255, rows 168-191) at the bottom left corner, over the monster: copied, a
     * tap on it touches the game's. */
    blit(main, 0, SCREEN_H - 24, bottom, SCREEN_W - 32, SCREEN_H - 24, 32, 24);
    enum { LX = 120, FIRST_Y = 38 };
    if (xl_frame(XL_BESTIARY, sc.obj, bottom, LX, BESTIARY_LIST_Y, SCREEN_H)) {
        int lw = xl_width();
        xl_place(SCREEN_W - lw);
        painted(LX, BESTIARY_LIST_Y, SCREEN_W, SCREEN_H);
        for (int y = BESTIARY_LIST_Y; y < SCREEN_H; y++) /* the top screen's backdrop beside the panel (its fade to
                                                       * x 119) continued at its lightest behind the list */
            for (int x = LX; x < SCREEN_W; x++) main[y * SCREEN_W + x] = top[(24 + (y - 24) % 12) * SCREEN_W + LX - 1];
        xl_draw(main);
        add_tap(SCREEN_W - lw, BESTIARY_LIST_Y, SCREEN_W, SCREEN_H, SS_TAP_LIST, 0, FIRST_Y - BESTIARY_LIST_Y);
        return;
    }
    for (int i = 0; i < 4; i++) {
        int sy = 40 + 28 * i, dy = BESTIARY_LIST_Y + BESTIARY_ROW * i;
        blit(main, 120, dy, bottom, 16, sy, 32, BESTIARY_ROW);
        blit(main, 152, dy, bottom, 76, sy, 96, BESTIARY_ROW);
        blit(main, 248, dy, bottom, 200, sy, 8, BESTIARY_ROW);
    }
}

static void compose_bestiary(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    /* The panel: Attributes at its known places, Elements and Techs (any number of lines) reflowed. */
    cp(main, top, SCREEN_W * SCREEN_H * 4);
    cp(main, bottom, 24 * SCREEN_W * 4); /* the tabs over the title */
    if (bestiary_tab(bottom)) bestiary_reflow(main, top);
    else bestiary_stats(main, top, bottom);
    bestiary_list(sc, main, top, bottom);
}

/* Shops (see the top). Top screen: title rows 0-23, the members in two columns of 128 (the party at the left, the
 * others at the right), a member every 40 rows from row 24: the sprite x 16-31, the name x 40-67 at rows 10-17 of
 * the member's 40, then two lines of text (9 rows from row 21: attack, from row 31: defense): the icon x 40-48,
 * the value right-aligned at x 80, and for a member who can use the item highlighted an arrow x 91-97 and the
 * value with it from x 104 (blue: higher, red: lower). Text and icons are white, black or coloured on a dark
 * backdrop (never black, no channel above 80; its tint follows the menu colour). Bottom screen: tabs rows 0-23,
 * backdrop rows 24-37, everything else in rows 38-167, the help bar from row 168 (the item's description, white on
 * black shadow, rows 176-185). Main screen: tabs, the bottom screen from row 38 at row 24, then the members as lines
 * of text in a 3 x 3 grid (the party on the first line): the name and the stat the item changes (defense if only
 * defense values are coloured, else attack), these spans of its line packed.
 * The item's panel (x 8-127, rows 64-159, with its shadow) holds up to three lines of text 16 rows apart and the
 * members who can use the item in rows 122-151: the lines go 8 rows apart, and under them a box of the panel's own
 * rows shows the description in up to three lines, broken between words.
 * The Japanese game's letters are taller and wider (Steam's Asian languages' in the panel too): a line of the panel
 * is 10 rows from row 72, a name x 40-88 from row 8 of the member's 40, a value 21 columns, so the panel's lines go
 * 10 rows apart and the members in two columns. */
#define SHOP_SHIFT 14
#define SHOP_B_X 224    /* the help bar's B button: x 224-254, rows 168-190 of the bottom screen... */
#define SHOP_B_W 31
#define SHOP_B_Y 168
#define SHOP_B_H 23
#define SHOP_UP_X 178      /* the list's arrows: x 180-203, the up one rows 26-37 of the bottom screen, the down one */
#define SHOP_UP_W 28       /* rows 150-161 (on the main screen 136-147), with a pixel or two around */
#define SHOP_UP_H 14
#define SHOP_DOWN_TO_Y 135
#define SHOP_LIST_X0 136   /* the list on the main screen (its items x 136-247 from row 26) */
#define SHOP_LIST_X1 248
#define SHOP_LIST_Y0 24
#define SHOP_LIST_Y1 134
#define SHOP_B_TO_Y 134 /* ...on the main screen in the empty rows 134-156 under the list (the grid from 157) */
#define SHOP_B_BOX_X 137 /* ...in the purchase box, left of its button (x 168-247, main rows 122-144) */
#define SHOP_B_BOX_Y 122
#define SHOP_GRID_Y 154
#define SHOP_LINE_H 11
static const struct { uint8_t x, w; } SHOP_SPANS[] = {{40, 9}, {66, 15}, {91, 7}, {104, 16}};
#define SHOP_PANEL_X 8
#define SHOP_PANEL_W 120
#define SHOP_PANEL_Y 50 /* on the main screen */
#define SHOP_PANEL_H 96
typedef struct { uint8_t y, h; } ShopRows;
static const ShopRows SHOP_PANEL_ROWS[] = {{64, 5}, {74, 8}, {90, 8}, {106, 8}, {122, 30}, {154, 6}};
static const ShopRows SHOP_PANEL_TALL[] = {{64, 5}, {72, 10}, {88, 10}, {104, 10}, {120, 32}, {154, 6}};
/* A member's line in tall letters: the name, then the icon, the value, the arrow and the new value. */
static const struct { uint8_t x, w, to; } SHOP_TALL_SPANS[] = {{41, 8, 49}, {59, 21, 58}, {88, 10, 79}, {99, 21, 89}};
#define SHOP_TALL_NAME_W 49
#define SHOP_TALL_COL_W 111

/* Text, icons: black, or a channel above 80, or above the backdrop's own where it is brighter (some Window Designs'):
 * its brightest in the column's rows 24-31, over the names, and a dither step. */
static void blit_shop_fg(uint32_t *main, int dx, int dy, const uint32_t *top, int sx, int sy, int w, int h) {
    for (int x = 0; x < w; x++) {
        uint32_t limit[3] = {80, 80, 80};
        for (int y = 24; y < 32; y++)
            for (int c = 0; c < 3; c++) {
                uint32_t v = top[y * SCREEN_W + sx + x] >> 8 * c & 0xFF;
                if (v > 80) limit[c] = SDL_max(limit[c], v + 32);
            }
        for (int y = 0; y < h; y++) {
            const uint32_t *pp = &top[(sy + y) * SCREEN_W + sx + x];
            uint32_t p = *pp;
            if (p == BLACK || (p & 0xFF) > limit[0] || (p >> 8 & 0xFF) > limit[1] || (p >> 16 & 0xFF) > limit[2])
                put_text(&main[(dy + y) * SCREEN_W + dx + x], pp);
        }
    }
}

static void blit_shop_panel_row(uint32_t *main, int dy, const uint32_t *bottom, int sy) {
    cp(&main[dy * SCREEN_W + SHOP_PANEL_X], &bottom[sy * SCREEN_W + SHOP_PANEL_X], SHOP_PANEL_W * 4);
}

/* A row of the panel with no text (columns inside its frame). */
static int shop_panel_blank(const uint32_t *bottom, int y0, int h) {
    for (int y = y0; y < y0 + h; y++)
        for (int x = 14; x < 122; x++)
            if (bottom[y * SCREEN_W + x] == BLACK || bottom[y * SCREEN_W + x] == 0xFFFFFFFFu) return 0;
    return 1;
}

/* over: the description runs under the help bar's B button (a translation's, longer than the bar): it is read from the
 * game's text, whole. Whether the item's panel is there. */
static int compose_shop_panel(Scene sc, uint32_t *main, const uint32_t *bottom, int *over) {
    enum { TEXT_X0 = 6, TEXT_X1 = 222, TEXT_Y = 175, TEXT_H = 11, STRIP_W = 320, BOX_X = 13, BOX_W = 110, WORD_GAP = 3, LINES = 3 };
    static uint32_t strip[TEXT_H * STRIP_W]; /* the description on one line; 0: no text */
    memset(strip, 0, sizeof strip);
    *over = 0;
    for (int y = 0; y < TEXT_H; y++)
        for (int x = TEXT_X0; x < TEXT_X1; x++) {
            uint32_t p = bottom[(TEXT_Y + y) * SCREEN_W + x];
            if ((p != BLACK && p != 0xFFFFFFFFu) || p == bottom[172 * SCREEN_W + x]) continue; /* row 172: over the text; the bar's frame, white in the blue design */
            strip[y * STRIP_W + x] = p;
            *over |= x >= TEXT_X1 - 4; /* up to the button: under it too, maybe */
        }
    int whole = 0, id = *over ? shop_list_chosen(sc.obj) : -1;
    static uint8_t mask[TEXT_H * STRIP_W];
    if (id >= 0 && gl_item_text("item_mes.msg", (uint16_t)id, bottom, TEXT_X0 + 2, TEXT_Y, TEXT_X1, mask, STRIP_W, TEXT_H)) {
        whole = 1;
        for (int i = 0; i < TEXT_H * STRIP_W; i++) strip[i] = !mask[i] ? 0 : mask[i] == 3 ? BLACK : 0xFFFFFFFFu;
    }
    /* The panel, whatever the Window Design: the shadow over it and its own under it in one colour, and a light edge
     * under the first; else nothing is there (Buy / Sell, nothing available). */
    uint32_t shadow = bottom[63 * SCREEN_W + 64];
    if (bottom[159 * SCREEN_W + 64] != shadow || green(bottom[64 * SCREEN_W + 64]) <= 2 * green(shadow) + 4) return 0;
    uint8_t used[STRIP_W] = {0};
    int last = -1;
    for (int x = TEXT_X0; x < STRIP_W; x++) {
        for (int y = 0; y < TEXT_H; y++) used[x] |= strip[y * STRIP_W + x] != 0;
        if (used[x]) last = x;
    }
    int from[LINES], to[LINES], lines = 0;
    for (int at = TEXT_X0; lines < LINES; at = to[lines++]) {
        while (at <= last && !used[at]) at++;
        if (at > last) break;
        int end = at + BOX_W;
        if (last < end) {
            end = last + 1;
        } else {
            int run = 0, word_end = 0, letter_end = 0;
            for (int x = at; x < at + BOX_W; x++) {
                if (used[x]) run = 0;
                else if (++run == WORD_GAP) word_end = x - WORD_GAP + 1;
                else if (run == 1) letter_end = x;
            }
            if (word_end || letter_end) end = word_end ? word_end : letter_end; /* no space (Japanese): between letters */
        }
        from[lines] = at, to[lines] = end;
    }
    int tall = !shop_panel_blank(bottom, 72, 2);
    const ShopRows *rows = tall ? SHOP_PANEL_TALL : SHOP_PANEL_ROWS;
    int skip[SDL_arraysize(SHOP_PANEL_ROWS)] = {0}, panel_h = SHOP_PANEL_H, pitch = 10;
    if (tall) {
        /* What the description's lines need: from the rows without text, else the panel grows into the gap under it. */
        int need = 5 + 3 * 10 + 32 + 6 + 3 + SDL_max(lines, 1) * pitch + 1 + 6 - SHOP_PANEL_H;
        for (int i = 3; i <= 4 && need > 0; i++)
            if (shop_panel_blank(bottom, rows[i].y, rows[i].h)) skip[i] = SDL_min(need, rows[i].h), need -= skip[i];
        if (need > 7) lines--, need -= pitch; /* a third line beside equipment's stats: no room */
        panel_h += SDL_max(need, 0);
    } else if (lines == 3) { /* 8 rows of the panel without text make room, its third line's or among the members' */
        int cut = shop_panel_blank(bottom, 106, 8) ? 3 : shop_panel_blank(bottom, 122, 30) ? 4 : -1;
        if (cut < 0) lines = 2;
        else skip[cut] = 8, pitch = 9;
    }
    int dy = SHOP_PANEL_Y;
    for (int i = 0; i < (int)SDL_arraysize(SHOP_PANEL_ROWS); i++) {
        for (int y = skip[i]; y < rows[i].h; y++) blit_shop_panel_row(main, dy++, bottom, rows[i].y + y);
    }
    /* The box: the panel's top edge, its fill above the first line (rows 68-73, tall letters' 68-71), repeated, and its
     * bottom edge. */
    int box = dy, fill = tall ? 4 : 6;
    for (int y = 0; y < 4; y++) blit_shop_panel_row(main, dy++, bottom, 64 + y);
    while (dy < SHOP_PANEL_Y + panel_h - 6) blit_shop_panel_row(main, dy, bottom, 68 + (dy - box) % fill), dy++;
    for (int y = 0; y < 6; y++) blit_shop_panel_row(main, dy++, bottom, 154 + y);
    for (int line = 0; line < lines; line++)
        for (int y = 0; y < TEXT_H; y++)
            for (int x = from[line]; x < to[line]; x++) {
                const uint32_t *p = &strip[y * STRIP_W + x];
                if (*p) put_text(&main[(box + 3 + line * pitch + y) * SCREEN_W + BOX_X + x - from[line]],
                                 whole ? p : &bottom[(TEXT_Y + y) * SCREEN_W + x]);
            }
    return 1;
}

/* Whether any member's line (from row 21: attack, 31: defense) has a value with the item in colour. */
static int shop_changed(const uint32_t *top, int line) {
    for (int m = 0; m < 8; m++) {
        for (int y = 0; y < 7; y++) {
            const uint32_t *row = &top[(24 + 40 * (m & 3) + line + y) * SCREEN_W + 128 * (m >> 2)];
            for (int x = 104; x < 120; x++) {
                int r = row[x] & 0xFF, g = (row[x] >> 8) & 0xFF, b = (row[x] >> 16) & 0xFF;
                if (SDL_max(r, b) >= 200 && SDL_min(r, g) <= 100) return 1; /* red or blue text, not the backdrop */
            }
        }
    }
    return 0;
}

/* Whether member m (0-7, down the two columns; 3: none) has a name in rows y0 to y1 of its 40. */
static int shop_named(const uint32_t *top, int m, int y0, int y1) {
    for (int y = 24 + 40 * (m & 3) + y0; y < 24 + 40 * (m & 3) + y1 && m != 3; y++)
        for (int x = 128 * (m >> 2) + 40; x < 128 * (m >> 2) + 68; x++)
            if (top[y * SCREEN_W + x] == 0xFFFFFFFFu) return 1;
    return 0;
}

/* The members in tall letters: two columns, the party first; a fourth line closer together. */
static void shop_members_tall(uint32_t *main, const uint32_t *top, int line) {
    int count = 0;
    for (int m = 0; m < 8; m++) count += shop_named(top, m, 8, 17);
    int y0 = count > 6 ? SHOP_GRID_Y - 2 : SHOP_GRID_Y + 3, pitch = count > 6 ? 10 : SHOP_LINE_H;
    for (int m = 0, n = 0; m < 8; m++) {
        if (!shop_named(top, m, 8, 17)) continue;
        int sx = 128 * (m >> 2), sy = 24 + 40 * (m & 3), x = 2 + SHOP_TALL_COL_W * (n % 2), y = y0 + pitch * (n / 2);
        n++;
        blit_shop_fg(main, x, y, top, sx + 40, sy + 8, SHOP_TALL_NAME_W, 10);
        for (size_t k = 0; k < SDL_arraysize(SHOP_TALL_SPANS); k++) {
            int from = sx + SHOP_TALL_SPANS[k].x, w = SHOP_TALL_SPANS[k].w, text = k < 2; /* no arrow or new value: no shadow */
            for (int i = 0; i < 8 * w && !text; i++) text = top[(sy + line + i / w) * SCREEN_W + from + i % w] == BLACK;
            if (text) blit_shop_fg(main, x + SHOP_TALL_SPANS[k].to, y + 2, top, from, sy + line, w, 8);
        }
    }
}

static void compose_shop(Scene sc, uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    shop_list_frame(sc.obj, bottom);
    cp(main, bottom, 24 * SCREEN_W * 4);
    cp(&main[24 * SCREEN_W], &bottom[(24 + SHOP_SHIFT) * SCREEN_W], (SHOP_GRID_Y - 24) * SCREEN_W * 4);
    /* The backdrop the shift left out (rows 24-37), under the grid; the up arrow's columns there as a frame without
     * the arrow showed them (kept), else from left of them. */
    static uint32_t under_arrow[SHOP_SHIFT][SHOP_UP_W], under_down[SHOP_UP_H][SHOP_UP_W]; /* the down arrow's columns
                                                                                         * as a frame without it showed them */
    static int have_under, have_down;
    int up = shop_list_arrow(bottom, 26);
    if (!up) {
        for (int y = 0; y < SHOP_SHIFT; y++) cp(under_arrow[y], &bottom[(24 + y) * SCREEN_W + SHOP_UP_X], SHOP_UP_W * 4);
        have_under = 1;
    }
    for (int y = SHOP_GRID_Y; y < SCREEN_H; y++) {
        int r = (y - SHOP_GRID_Y) % SHOP_SHIFT;
        const uint32_t *row = &bottom[(24 + r) * SCREEN_W];
        cp(&main[y * SCREEN_W], row, SCREEN_W * 4);
        if (up) cp(&main[y * SCREEN_W + SHOP_UP_X], have_under ? under_arrow[r] : have_down ? under_down[r] : &row[SHOP_UP_X - SHOP_UP_W],
                   SHOP_UP_W * 4); /* none yet: the same columns under the list */
    }
    int over, box = compose_shop_panel(sc, main, bottom, &over) && !shop_list_open(sc.obj); /* the purchase box */
    /* The list scrolls under the finger (shop_list.c; main.c, SS_TAP_LIST), not by its arrows: its down arrow under
     * it painted over with the backdrop beside it (its up arrow is above the list, where the shift leaves it out).
     * Then the help bar's B button (the way out: the grid takes the bar's place) in the empty rows under the list. */
    int down = shop_list_arrow(bottom, 150);
    for (int y = 0; y < SHOP_UP_H && !down && shop_list_shown(); y++)
        cp(under_down[y], &main[(SHOP_DOWN_TO_Y + y) * SCREEN_W + SHOP_UP_X], SHOP_UP_W * 4), have_down = 1;
    for (int y = SHOP_DOWN_TO_Y; y < SHOP_DOWN_TO_Y + SHOP_UP_H && down; y++)
        cp(&main[y * SCREEN_W + SHOP_UP_X], have_down ? under_down[y - SHOP_DOWN_TO_Y] : have_under ? under_arrow[(y - SHOP_DOWN_TO_Y) % SHOP_SHIFT]
           : &main[y * SCREEN_W + SHOP_UP_X - SHOP_UP_W], SHOP_UP_W * 4); /* none yet: the same columns above the list */
    /* The game's rows sliding a step reach over the backdrop around its list: as the last frame without showed it. */
    static uint32_t calm[SCREEN_H - SHOP_LIST_Y1][SHOP_LIST_X1 - SHOP_LIST_X0];
    int sliding = shop_list_sliding();
    for (int y = SHOP_LIST_Y1; y < SCREEN_H; y++) {
        uint32_t *row = &main[y * SCREEN_W + SHOP_LIST_X0], *was = calm[y - SHOP_LIST_Y1];
        if (sliding) cp(row, was, sizeof calm[0]);
        else if (shop_list_shown()) memcpy(was, row, sizeof calm[0]);
    }
    shop_list_draw(main);
    int bx = box ? SHOP_B_BOX_X : SHOP_B_X, by = box ? SHOP_B_BOX_Y : SHOP_B_TO_Y;
    add_tap(bx, by, bx + SHOP_B_W, by + SHOP_B_H, SS_TAP_TOUCH, SHOP_B_X + SHOP_B_W / 2, SHOP_B_Y + SHOP_B_H / 2); /* before the list's, which it is over in the box */
    add_tap(SHOP_LIST_X0, SHOP_LIST_Y0, SHOP_LIST_X1, SHOP_LIST_Y1, SS_TAP_LIST, 0, SHOP_SHIFT);
    static uint32_t button[SHOP_B_H][SHOP_B_W]; /* as a frame without the description over it showed it, in these colours */
    for (int y = 0; y < SHOP_B_H && !over; y++) memcpy(button[y], &bottom[(SHOP_B_Y + y) * SCREEN_W + SHOP_B_X], sizeof button[y]);
    int kept = over && !memcmp(button[0], &bottom[SHOP_B_Y * SCREEN_W + SHOP_B_X], sizeof button[0]);
    for (int y = 0; y < SHOP_B_H; y++)
        cp(&main[(by + y) * SCREEN_W + bx], kept ? button[y] : &bottom[(SHOP_B_Y + y) * SCREEN_W + SHOP_B_X], SHOP_B_W * 4);
    int line = shop_changed(top, 21) || !shop_changed(top, 31) ? 21 : 31;
    for (int m = 0; m < 8; m++)
        if (shop_named(top, m, 8, 10)) { /* letters above the others' first row */
            shop_members_tall(main, top, line);
            return;
        }
    for (int m = 0, n = 0; m < 8; m++) { /* the party (three at most), then the others */
        int sx = 128 * (m >> 2), sy = 24 + 40 * (m & 3);
        if (!shop_named(top, m, 10, 17)) {
            if (m < 3) n = 3; /* the party ends: the others from the second line */
            continue;
        }
        int x = 85 * (n % 3) + 2, y = SHOP_GRID_Y + 3 + SHOP_LINE_H * (n / 3);
        n++;
        blit_shop_fg(main, x, y, top, sx + 40, sy + 9, 28, 9); /* the name */
        x += 29;
        for (size_t k = 0; k < SDL_arraysize(SHOP_SPANS); k++) {
            blit_shop_fg(main, x, y, top, sx + SHOP_SPANS[k].x, sy + line, SHOP_SPANS[k].w, 9);
            x += SHOP_SPANS[k].w + 1;
        }
    }
}

/* The age selector: the map of the chosen age on the top screen; the selector on the bottom one, sprites over
 * the swirl of an affine BG: the ring (64x64 + 64x32 at x 88, rows 40-135), the age's name with a line to the
 * ring (above it, rows 7-35, or under it, rows 140-147; up to x 250), A Warp and B buttons (rows 150-172). The
 * main screen shows a second picture of the bottom screen that the renderer draws with the sprites starting
 * above AGES_SELECTOR_ROWS (ring, line and name) AGES_SHIFT columns left (ss_bottom_shift), the swirl and the
 * buttons in place, and the map at half size right of the ring, the two centred together, under the sprites
 * (Middle Ages' name, beside the ring, reaches over it). That picture has the
 * widescreen margins (wide_w columns), the swirl continuing into them. */
#define AGES_SHIFT 44
#define AGES_SELECTOR_ROWS 148 /* the buttons' sprites start below */
#define AGES_RING_X 88         /* the ring's columns on the DS: 88-145 */
#define AGES_RING_W 58
#define AGES_GAP 10            /* between ring and map */
#define AGES_RING_Y 40         /* the ring's rows: 40-135 */
#define AGES_RING_H 96
#define AGES_MAP_X 26          /* the map's parchment on the top screen, halved to MAP_W x MAP_H */
#define AGES_MAP_Y 26
#define AGES_MAP_W 102
#define AGES_MAP_H 70          /* the parchment ends at row 165: the screen's dark backdrop below */
#define AGES_MAP_TO_Y (AGES_RING_Y + (AGES_RING_H - AGES_MAP_H) / 2) /* the map's top row: centred on the ring */

/* The top screen's backdrop around the parchment is grey, the parchment never. */
static int grey(uint32_t c) { return (c & 0xFF) == (c >> 8 & 0xFF) && (c & 0xFF) == (c >> 16 & 0xFF); }

/* The average of a 2x2 block of the map; on its outer pixels only of the parchment's (its corners are rounded):
 * 0 when there is none there. */
static uint32_t map_pixel(const uint32_t *p, int edge) {
    const uint32_t px[4] = {p[0], p[1], p[SCREEN_W], p[SCREEN_W + 1]};
    uint32_t sum[4] = {0}, n = 0;
    for (int i = 0; i < 4; i++) {
        if (edge && grey(px[i])) continue;
        for (int s = 0; s < 4; s++) sum[s] += px[i] >> 8 * s & 0xFF;
        n++;
    }
    uint32_t out = 0;
    for (int s = 0; n && s < 4; s++) out |= (sum[s] + n / 2) / n << 8 * s;
    return out;
}

/* Touch on the age selector (the DS turns the ring with the stylus on the hidden bottom screen): Up and Down arrows
 * beside the map (the previous and next age), a drag over the ring turning it a step every few rows, and the game's
 * own Warp and B buttons (in place below the selector) as A and B. Taps in the 256 columns of the 4:3 view. */
#define AGES_ARROW_X 222 /* right of the map (its columns 112-213): the age's name swings left of the ring */
#define AGES_ARROW_W 30
#define AGES_ARROW_UP_Y 50
#define AGES_ARROW_DOWN_Y 96
#define AGES_ARROW_H 30
#define AGES_WARP_X0 70   /* the Warp button (x 73-101, rows 152-170 on the bottom screen) and B (x 153-181), with a */
#define AGES_WARP_X1 105  /* few pixels around */
#define AGES_B_X0 150
#define AGES_B_X1 185
#define AGES_BUTTON_Y0 148
#define AGES_BUTTON_Y1 176

/* A steel arrow button (as the runtime's others: grey edge, dark face, white arrow), up or down, at (x, y) of the
 * main screen (w columns). */
static void ages_arrow(uint32_t *main, int w, int x, int y, int up) {
    for (int r = 0; r < AGES_ARROW_H; r++) {
        for (int c = 0; c < AGES_ARROW_W; c++) {
            int edge = r < 2 || c < 2 || r >= AGES_ARROW_H - 2 || c >= AGES_ARROW_W - 2;
            int corner = (r < 2 || r >= AGES_ARROW_H - 2) && (c < 2 || c >= AGES_ARROW_W - 2);
            if (corner) continue;
            uint32_t v = edge ? 0x8C : (uint32_t)(0x3A + r * 0x18 / AGES_ARROW_H);
            main[(y + r) * w + x + c] = 0xFF000000u | (v + 8) << 16 | (v + 4) << 8 | v;
        }
    }
    for (int r = 0; r < 9; r++) { /* the arrow: 9 rows, widening to 17 columns */
        int ry = up ? r : 8 - r, cx = x + AGES_ARROW_W / 2;
        for (int c = -r; c <= r; c++) main[(y + 11 + ry) * w + cx + c] = 0xFFFFFFFFu;
    }
}

static void ages_touch(uint32_t *main, int wide_w) {
    int ox = (wide_w - SCREEN_W) / 2; /* the 4:3 view's first column in main */
    ages_arrow(main, wide_w, ox + AGES_ARROW_X, AGES_ARROW_UP_Y, 1);
    ages_arrow(main, wide_w, ox + AGES_ARROW_X, AGES_ARROW_DOWN_Y, 0);
    add_tap(AGES_ARROW_X, AGES_ARROW_UP_Y, AGES_ARROW_X + AGES_ARROW_W, AGES_ARROW_UP_Y + AGES_ARROW_H, SS_TAP_KEYS, KEY_UP, 0);
    add_tap(AGES_ARROW_X, AGES_ARROW_DOWN_Y, AGES_ARROW_X + AGES_ARROW_W, AGES_ARROW_DOWN_Y + AGES_ARROW_H, SS_TAP_KEYS, KEY_DOWN, 0);
    add_tap(AGES_WARP_X0, AGES_BUTTON_Y0, AGES_WARP_X1, AGES_BUTTON_Y1, SS_TAP_KEYS, KEY_A, 0);
    add_tap(AGES_B_X0, AGES_BUTTON_Y0, AGES_B_X1, AGES_BUTTON_Y1, SS_TAP_KEYS, KEY_B, 0);
    add_tap(0, AGES_RING_Y - 8, AGES_RING_X - AGES_SHIFT + AGES_RING_W + 8, AGES_RING_Y + AGES_RING_H + 8,
            SS_TAP_DRAG, 0, 0);
}

static void compose_ages(uint32_t *main, const uint32_t *top, const uint32_t *shifted, const uint8_t *sprite,
                         int wide_w) {
    cp(main, shifted, (size_t)wide_w * SCREEN_H * 4);
    int mx = (wide_w - SCREEN_W) / 2 + AGES_RING_X - AGES_SHIFT + AGES_RING_W + AGES_GAP, my = AGES_MAP_TO_Y;
    for (int y = 0; y < AGES_MAP_H; y++) {
        for (int x = 0; x < AGES_MAP_W; x++) {
            const uint32_t *p = &top[(AGES_MAP_Y + 2 * y) * SCREEN_W + AGES_MAP_X + 2 * x];
            int edge = x < 2 || y < 2 || x >= AGES_MAP_W - 2 || y >= AGES_MAP_H - 2;
            uint32_t c = map_pixel(p, edge);
            int at = (my + y) * wide_w + mx + x;
            if (c && !sprite[at]) main[at] = c; /* else the swirl, or a sprite */
        }
    }
    ages_touch(main, wide_w);
}

/* The world map's whole era map (the top screen): its way back, the game's B button, is on the bottom screen alone,
 * which is otherwise black. With touch (Android), where no pad is shown here, it is put in the same corner of the
 * top screen and a tap touches it: without it a phone could not leave the map. */
enum { MAP_B_X = 224, MAP_B_Y = 168, MAP_B_W = 32, MAP_B_H = 24 };
static void compose_map_view(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    blit(main, 0, 0, top, 0, 0, SCREEN_W, SCREEN_H);
    if (!vpad_enabled() || mm_modern()) return; /* modern: its Back button is mm_hint.c's */
    blit(main, MAP_B_X, MAP_B_Y, bottom, MAP_B_X, MAP_B_Y, MAP_B_W, MAP_B_H);
    add_tap(MAP_B_X, MAP_B_Y, MAP_B_X + MAP_B_W, MAP_B_Y + MAP_B_H, SS_TAP_TOUCH, MAP_B_X + MAP_B_W / 2, MAP_B_Y + MAP_B_H / 2);
}

/* Whether a screen is one plain colour. */
static int blank(const uint32_t *px) {
    for (int i = 1; i < SCREEN_W * SCREEN_H; i++) {
        if (px[i] != px[0]) return 0;
    }
    return 1;
}

/* The game Clear screen: rows of the top screen (title 34-45, party 79-118, clear count 159-168) packed over the
 * bottom screen's box (rows 32-126) made smaller, then its Yes / No buttons (rows 136-159) when shown. The box is
 * mostly empty stone around one or two lines of text (rows 42-105 inside its edges, the A icon in its bottom edge),
 * so it keeps its top edge, the rows of its text (lighter than any stone) with a little stone around them and its
 * bottom edge. While the text fades in or out (too dim to find) the rows found last are kept, so the box keeps its
 * size. */
#define CLEAR_TEXT_Y0 42
#define CLEAR_TEXT_Y1 105
static uint8_t clear_rows[CLEAR_TEXT_Y1 + 1]; /* rows of the box's text, with their margin */

static int clear_text_row(const uint32_t *bottom, int y) {
    for (int x = 24; x < SCREEN_W - 48; x++) { /* left of the A icon */
        uint32_t p = bottom[y * SCREEN_W + x];
        if ((p & 0xFF) > 0x90 && (p >> 8 & 0xFF) > 0x90 && (p >> 16 & 0xFF) > 0x90) return 1;
    }
    return 0;
}

typedef struct ClearPart { const uint32_t *src; int y0, y1, gap; } ClearPart;

static void compose_clear(uint32_t *main, const uint32_t *top, const uint32_t *bottom) {
    if (blank(bottom)) {
        cp(main, top, SCREEN_W * SCREEN_H * 4);
        return;
    }
    uint8_t rows[CLEAR_TEXT_Y1 + 1] = {0};
    int found = 0;
    for (int y = CLEAR_TEXT_Y0; y <= CLEAR_TEXT_Y1; y++) {
        if (!clear_text_row(bottom, y)) continue;
        found = 1;
        for (int m = y - 4; m <= y + 4; m++)
            if (m >= CLEAR_TEXT_Y0 && m <= CLEAR_TEXT_Y1) rows[m] = 1;
    }
    if (found) memcpy(clear_rows, rows, sizeof rows);
    ClearPart parts[16];
    int n = 0;
    parts[n++] = (ClearPart){top, 34, 45, 0};
    parts[n++] = (ClearPart){top, 79, 118, 6};
    parts[n++] = (ClearPart){top, 159, 168, 4};
    parts[n++] = (ClearPart){bottom, 32, CLEAR_TEXT_Y0 - 1, 8}; /* the box's top edge */
    for (int y = CLEAR_TEXT_Y0; y <= CLEAR_TEXT_Y1 && n < 14; y++) {
        if (!clear_rows[y] || (y > CLEAR_TEXT_Y0 && clear_rows[y - 1])) continue;
        int end = y;
        while (end < CLEAR_TEXT_Y1 && clear_rows[end + 1]) end++;
        parts[n++] = (ClearPart){bottom, y, end, 0};
    }
    parts[n++] = (ClearPart){bottom, CLEAR_TEXT_Y1 + 1, 126, 0}; /* its bottom edge with the A icon */
    int buttons = 0;
    for (int i = 136 * SCREEN_W; i < 160 * SCREEN_W && !buttons; i++) buttons = bottom[i] != bottom[0];
    if (buttons) parts[n++] = (ClearPart){bottom, 134, 161, 6};
    int h = 0;
    for (int k = 0; k < n; k++) h += parts[k].gap + parts[k].y1 - parts[k].y0 + 1;
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) main[i] = top[0];
    for (int k = 0, y = h < SCREEN_H ? (SCREEN_H - h) / 2 : 0; k < n; k++) {
        y += parts[k].gap;
        int rows_n = parts[k].y1 - parts[k].y0 + 1;
        if (y + rows_n > SCREEN_H) rows_n = SCREEN_H - y;
        if (rows_n <= 0) break;
        cp(&main[y * SCREEN_W], &parts[k].src[parts[k].y0 * SCREEN_W], (size_t)rows_n * SCREEN_W * 4);
        y += rows_n;
    }
}

/* The field's pause (ov000 func 0x0210155c, START): dims both screens and loops until START, with the byte
 * at *(0x0207b520) + 0x407 set to 0xff meanwhile. */
static int field_paused(void) {
    if (!rt_overlay_resident(0)) return 0;
    uint32_t base = rt_r32(GAME_ADDR(0x0207b520u, 0x0207b540u));
    return base >> 24 == 0x02 && rt_r8(base + 0x407) == 0xff;
}

int ss_paused(void) { return current().kind == SCENE_FIELD && field_paused(); }
int ss_in_map_view(void) { return current().kind == SCENE_MAP_VIEW; }
int ss_in_field(void) { return current().kind == SCENE_FIELD; }
int ss_in_extras(void) { int k = current().kind; return k >= SCENE_EXTRAS && k <= SCENE_ATLAS; }
int ss_play_started(void) {
    static int started; /* kept through scenes that say neither (between scenes, battles' own) */
    static uint64_t frame;
    if (rt_frame_count < frame) started = 0; /* powered on again (or an earlier state loaded: the scene tells next) */
    frame = rt_frame_count;
    int kind = current().kind;
    if (kind == SCENE_LOGOS || kind == SCENE_TITLE || kind == SCENE_SETTINGS || kind == SCENE_NAMING || attract_running()) started = 0;
    else if (kind != SCENE_OTHER) started = 1;
    return started;
}
int ss_in_warp(void) { return current().kind == SCENE_WARP; }
int ss_in_overworld(void) { return current().kind == SCENE_OVERWORLD; }
int ss_in_race(void) { return current().kind == SCENE_RACE; }
int ss_in_epoch_ride(void) { return current().kind == SCENE_EPOCH_RIDE; }
int ss_in_ages(void) { return current().kind == SCENE_AGES; }
int ss_in_lavos_fall(void) { return current().kind == SCENE_LAVOS_FALL; }
int ss_bottom_shift(int *rows) {
    *rows = AGES_SELECTOR_ROWS;
    return ss_enabled() && current().kind == SCENE_AGES && !mm_ages_on() ? AGES_SHIFT : 0;
}

static SDL_AtomicInt menu_place, minimap_rows, in_play;
int ss_in_play(void) { return SDL_GetAtomicInt(&in_play); }

int ss_menu_place(void) { return SDL_GetAtomicInt(&menu_place); }
static SDL_AtomicInt pad_wanted, battle_ui_wanted, battle_results, battle_touch;
int ss_pad_wanted(void) { return SDL_GetAtomicInt(&pad_wanted); }
int ss_battle_touch(void) { return SDL_GetAtomicInt(&battle_touch); }
int ss_battle_ui_wanted(void) { return SDL_GetAtomicInt(&battle_ui_wanted); }
int ss_battle_results(void) { return SDL_GetAtomicInt(&battle_results); }
static SDL_AtomicInt select_drawn;
void ss_set_select_drawn(int drawn) { SDL_SetAtomicInt(&select_drawn, drawn ? (int)current().obj : 0); } /* for this scene */
/* The game drew SELECT's "System settings" (patches.c) is part of a save state: its letters are in the game's RAM, and
 * loaded on the Settings screen without it, the painted label went over them (two copies a pixel apart). A state
 * from before the flag was kept: on Settings, the game drew it, unless it never does (the Japanese game). */
void ss_state(RtStateIO *s) {
    int v = SDL_GetAtomicInt(&select_drawn);
    if (rt_state_loading(s)) restyling = 0, style_set(0);
    if (rt_state_optional(s, "ss_select_drawn", &v, sizeof v)) {
        if (rt_state_loading(s)) SDL_SetAtomicInt(&select_drawn, v);
    } else if (rt_state_loading(s)) {
        SDL_SetAtomicInt(&select_drawn, RT_JAPAN ? 0 : (int)current().obj);
    }
}
int ss_select_opens_menu(void) {
    Scene sc = current();
    return !ss_enabled() ? 0 : sc.kind == SCENE_SETTINGS ? SS_SELECT_NEW_GAME : sc.kind == SCENE_OPTIONS ? SS_SELECT_MENU : 0;
}
int ss_minimap_rows(void) { return SDL_GetAtomicInt(&minimap_rows); }

/* The map panel is on the bottom screen: black just outside it, its parchment inside (red over blue whatever the
 * map, and through a fade until it is nearly black). */
static int map_panel_shown(const uint32_t *map) {
    enum { CX = SS_MAP_X + SS_MAP_W / 2, IN = 8, MIN_TINT = 8 };
    static const struct { short x, y; } inside[] = {
        {CX, SS_MAP_Y + 1}, {CX, SS_MAP_Y + SS_MAP_H - 2}, {SS_MAP_X + IN, SS_MAP_Y + IN}, {SS_MAP_X + SS_MAP_W - IN, SS_MAP_Y + IN},
        {SS_MAP_X + IN, SS_MAP_Y + SS_MAP_H - IN}, {SS_MAP_X + SS_MAP_W - IN, SS_MAP_Y + SS_MAP_H - IN},
    };
    if (!map || map[(SS_MAP_Y - 1) * SCREEN_W + CX] != BLACK || map[(SS_MAP_Y + SS_MAP_H) * SCREEN_W + CX] != BLACK) return 0;
    for (size_t i = 0; i < SDL_arraysize(inside); i++) {
        uint32_t p = map[inside[i].y * SCREEN_W + inside[i].x];
        if ((int)(p & 0xFF) < (int)((p >> 16) & 0xFF) + MIN_TINT) return 0;
    }
    return 1;
}

/* The field paused: how to open the System Settings menu, at the bottom of the main screen (w columns). */
static void pause_hint(uint32_t *main, int w, int h) {
    if (mm_modern()) return; /* mm_hint.c draws it */
    const char *hint = ui_text_in(ui_game_language(), "{SELECT} System Settings");
    ui_draw_text_in(main, w, hint, (w - ui_text_width(hint)) / 2, h - UI_FONT_H - 6, 0xFFFFFFFFu);
}

/* The main screen a straight copy of one picture (*from says which: no origins kept). */
static void copy_all(uint32_t *main, const uint32_t *src, size_t bytes, int *from, int which) {
    memcpy(main, src, bytes);
    *from = which;
}

int ss_compose(uint32_t *main, uint32_t *top, uint32_t *bottom, const uint32_t *wide, int wide_w, int wide_h,
               const uint32_t *bottom_shifted, const uint8_t *shifted_sprite, int *from, int32_t *origin, uint32_t *under,
               SsTaps *taps) {
    o_main = main, o_map = NULL, o_pending = origin, o_under = under, o_top = top, o_bottom = bottom, o_taps = taps;
    if (taps) taps->n = 0;
    letter_rows = 0;
    int rows; /* the modern Arena battle's: nothing is composed */
    Scene sc = current();
    if (sc.kind != SCENE_SHOP) shop_list_leave();
    extras_ready = 0;
    if (sc.kind != SCENE_THEATER && sc.kind != SCENE_GALLERY && sc.kind != SCENE_MUSIC && sc.kind != SCENE_DOJO &&
        sc.kind != SCENE_ITEM_BOOK && sc.kind != SCENE_ENDINGS && sc.kind != SCENE_ATLAS && sc.kind != SCENE_BESTIARY)
        xl_leave();
    *from = SS_FROM_NONE;
    read_design_backdrop();
    if (sc.kind != SCENE_EQUIP) equip_portrait = -1, equip_list_leave(); /* the page opens with its member's portrait */
    if (sc.kind != SCENE_ARENA_BATTLE) arena_item = -1, SDL_SetAtomicInt(&arena_choosing, 0);
    int paused = EGG_SINGLE_SCREEN && sc.kind == SCENE_FIELD && field_paused();
    mm_hint_set(!mm_modern() ? MM_HINT_NONE : paused ? MM_HINT_PAUSE : sc.kind == SCENE_MAP_VIEW && vpad_touching() && ss_main_alone() ? MM_HINT_BACK : MM_HINT_NONE);
    int title_menu = sc.kind == SCENE_TITLE && rt_r16(sc.obj + TITLE_PHASE) == TITLE_MENU;
    /* SELECT relabelled "System settings" (off, it stays the game's "Defaults") */
    int settings = ss_enabled() && (sc.kind == SCENE_SETTINGS || sc.kind == SCENE_OPTIONS);
    if (settings && (uint32_t)SDL_GetAtomicInt(&select_drawn) != sc.obj) relabel_select(bottom, sc.kind == SCENE_OPTIONS ? OPTIONS_SELECT_Y : SET_BUTTONS.y0);
    SDL_SetAtomicInt(&style_row, sc.kind == SCENE_SETTINGS && !restyling);
    if (sc.kind == SCENE_SETTINGS) draw_style_row(bottom);
    if (settings && sc.kind == SCENE_SETTINGS && vpad_enabled() && !ss_classic_only())
        relabel_touch(top, bottom, rt_r8(sc.obj + SETTINGS_ROW_SHOWN) == 0 && !SDL_GetAtomicInt(&style_shown));
    if (sc.kind == SCENE_SETTINGS && SDL_GetAtomicInt(&style_shown)) draw_style_page(top, bottom);
    SDL_SetAtomicInt(&menu_place, settings     ? SS_MENU_GAME_SETTINGS
                                  : paused     ? SS_MENU_PAUSE
                                  : title_menu ? SS_MENU_TITLE
                                               : SS_MENU_NONE);
    int map_ok = ss_enabled() && (sc.kind == SCENE_FIELD || sc.kind == SCENE_OVERWORLD) &&
                 !rt_overlay_resident(3) /* a battle */ && map_panel_shown(video_map_drawn());
    SDL_SetAtomicInt(&minimap_rows, map_ok ? video_box_top() : 0);
    int play = sc.kind == SCENE_FIELD || sc.kind == SCENE_WARP || sc.kind == SCENE_OVERWORLD || sc.kind == SCENE_RACE ||
               sc.kind == SCENE_EPOCH_RIDE || sc.kind == SCENE_LAVOS_FALL;
    SDL_SetAtomicInt(&in_play, play && !rt_overlay_resident(3));
    uint32_t cfg = rt_r32(CONFIG);
    int classic = cfg >> 24 == 0x02 && (rt_r8(cfg + 2) & 0x80u); /* Game Mode: a battle's interface */
    int touch = ss_main_alone() && play && rt_overlay_resident(3) && classic && mm_modern() && vpad_touching() && !attract_running() && !second_display_tv();
    SDL_SetAtomicInt(&battle_touch, touch);
    SDL_SetAtomicInt(&pad_wanted, !touch && (ss_main_alone() || display_portrait() || display_second_display()) && play && (!rt_overlay_resident(3) /* a battle */ || (classic && !mm_battle_paged())));
    /* the results ("Earned 6 EXP."): no menu left. The flag can come before a menu is done with (an enemy felled by
     * a counter while a member's target choice was open: the game still takes it), so not while one is commanded. */
    int won = rt_overlay_resident(3) && rt_r8(BATTLE_WON) && rt_r8(BATTLE_ACTING) > 2;
    int ds_battle = ss_main_alone() && play && rt_overlay_resident(3) && !classic && cfg >> 24 == 0x02;
    SDL_SetAtomicInt(&battle_ui_wanted, ds_battle && !won);
    SDL_SetAtomicInt(&battle_results, (ds_battle || touch || mm_battle_paged()) && won);
    if (play) { /* widescreen: the top screen with its margins (also with single screen mode off: the second window) */
        copy_all(main, wide, (size_t)wide_w * wide_h * 4, from, SS_FROM_WIDE);
        if (paused) pause_hint(main, wide_w, wide_h);
        return wide_w;
    }
    if (!ss_enabled()) {
        copy_all(main, top, SCREEN_W * SCREEN_H * 4, from, SS_FROM_TOP);
        if (paused) pause_hint(main, SCREEN_W, SCREEN_H);
        return SCREEN_W;
    }
    switch (sc.kind) {
    case SCENE_LOGOS:
        if (blank(top)) {
            copy_all(main, bottom, SCREEN_W * SCREEN_H * 4, from, SS_FROM_BOTTOM);
            break;
        }
        /* Square Enix (top rows 85-107) above Mobiclip (bottom rows 50-141), centred together. */
        for (int y = 0; y < SCREEN_H; y++) {
            const uint32_t *src = y < 60 ? &top[(y + 57) * SCREEN_W] : &bottom[(y - 21) * SCREEN_W];
            cp(&main[y * SCREEN_W], src, SCREEN_W * 4);
        }
        break;
    case SCENE_TITLE:
        compose_title(main, top, bottom);
        break;
    case SCENE_SETTINGS:
        compose_settings(sc, main, top, bottom);
        break;
    case SCENE_MENU:
        compose_menu(main, top, bottom);
        break;
    case SCENE_EQUIP:
        compose_equip(sc, main, top, bottom);
        break;
    case SCENE_ITEMS:
        compose_items(main, top, bottom);
        break;
    case SCENE_TECHS:
        compose_techs(main, top, bottom);
        break;
    case SCENE_OPTIONS:
        compose_options(sc, main, bottom);
        break;
    case SCENE_PARTY:
        compose_party(main, top, bottom);
        break;
    case SCENE_SAVE:
        compose_save(main, top, bottom);
        break;
    case SCENE_THEATER:
        compose_theater(sc, main, top, bottom);
        break;
    case SCENE_GALLERY:
        compose_gallery(sc, main, top, bottom);
        break;
    case SCENE_MUSIC:
        compose_music(sc, main, top, bottom);
        break;
    case SCENE_DOJO:
        compose_dojo(sc, main, top, bottom);
        break;
    case SCENE_ITEM_BOOK:
        compose_item_book(sc, main, top, bottom);
        break;
    case SCENE_ENDINGS:
        compose_endings(sc, main, top, bottom);
        break;
    case SCENE_ATLAS:
        compose_atlas(sc, main, top, bottom);
        break;
    case SCENE_SHOP:
        compose_shop(sc, main, top, bottom);
        break;
    case SCENE_BESTIARY:
        compose_bestiary(sc, main, top, bottom);
        break;
    case SCENE_ARENA:
        compose_arena(main, top, bottom);
        break;
    case SCENE_ARENA_SHOP:
        compose_arena_shop(sc, main, top, bottom);
        break;
    case SCENE_TRAIN:
        compose_train(main, top, bottom);
        break;
    case SCENE_TRAIN_ITEMS:
        compose_train_items(main, top, bottom);
        break;
    case SCENE_TRAIN_ERA:
        compose_train_era(main, top, bottom);
        break;
    case SCENE_AGES:
        if (mm_ages_on()) break;
        if (bottom_shifted) {
            compose_ages(main, top, bottom_shifted, shifted_sprite, wide_w);
            return wide_w;
        }
        copy_all(main, bottom, SCREEN_W * SCREEN_H * 4, from, SS_FROM_BOTTOM); /* the first frame, drawn before the scene was known */
        break;
    case SCENE_ARENA_BATTLE:
        if (!mm_arena_battle_rows(&rows)) compose_arena_battle(main, top, bottom);
        break;
    case SCENE_ARENA_RESULT:
        if (!mm_arena_battle_rows(&rows)) compose_arena_result(main, top, bottom);
        break;
    case SCENE_CREDITS:
        compose_credits(main, top, bottom);
        break;
    case SCENE_CLEAR:
        compose_clear(main, top, bottom);
        break;
    case SCENE_ARENA_PREP:
    case SCENE_EXTRAS:
        copy_all(main, bottom, SCREEN_W * SCREEN_H * 4, from, SS_FROM_BOTTOM);
        break;
    case SCENE_NAMING: {
        int entering = rt_r32(sc.obj + NAMING_STATE) == NAMING_ENTERING;
        copy_all(main, entering ? bottom : top, SCREEN_W * SCREEN_H * 4, from, entering ? SS_FROM_BOTTOM : SS_FROM_TOP);
        break;
    }
    case SCENE_MAP_VIEW:
        compose_map_view(main, top, bottom);
        break;
    default:
        copy_all(main, top, SCREEN_W * SCREEN_H * 4, from, SS_FROM_TOP);
        break;
    }
    if (sc.kind >= SCENE_EXTRAS && sc.kind <= SCENE_ATLAS) extras_hold(sc, main, bottom);
    if (*from == SS_FROM_NONE) origins_ready(); /* drawn without the copies: no pixel traced */
    return SCREEN_W;
}
