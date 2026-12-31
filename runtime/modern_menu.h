/* The modern menus (UI Style: Modern): the game's field menu drawn by the runtime, with none of the DS menu loaded or
 * drawn. The game goes into its menus through one function (main 0x0202edf8), which loads their code (overlays 12
 * and 18) and runs their scene; it is wrapped here, and instead waits in it for each VBlank, doing what the menu asks
 * with the game's own routines. The host thread takes the keys and draws. */
#pragma once

#include <stdint.h>

#include <SDL3/SDL.h>

/* The DS menu's page numbers (the byte at 0x0207321c). */
enum { MM_MAIN, MM_EQUIPMENT, MM_INVENTORY, MM_TECHS, MM_BESTIARY, MM_SETTINGS, MM_PARTY, MM_SAVE, MM_LOAD /* the title's files */, MM_DOORS,
       /* the front end's scenes: the numbers are ours */ MM_LOGOS = MM_DOORS, MM_TITLE, MM_NEW,
       MM_SHOP /* the game's number again */, /* the Arena of the Ages: ours */ MM_ARENA, MM_ARENA_SHOP,
       /* the title's Extras, with the Bestiary: ours */ MM_EXTRAS, MM_THEATER, MM_ART_GALLERY, MM_MUSIC_BOX, MM_DOJO, MM_ITEMS, MM_ENDING_LOG, MM_ATLAS,
       MM_NAME /* name entry, the game's 0xb */, MM_CLEAR /* after the credits: ours */, MM_CONFIG /* the SNES menu's settings: ours */, MM_PAGES };

typedef enum {
    MM_REQ_NONE,
    MM_REQ_CLOSE,    /* back to the game; the title: a the front end's next state, b the entry; New Game: a begin, b bit 0 Wait, bit 1 no movies */
    MM_REQ_OLD_PAGE, /* a: the DS menu's page, until it is left */
    MM_REQ_MOVIE,    /* a: the Theater's row */
    MM_REQ_MUSIC,    /* a: the game's number for it, 0 none, -1 the Extras' own */
    /* mm_game.c's */
    MM_REQ_EQUIP,    /* a: character, b: kind, c: item */
    MM_REQ_ITEM,     /* a: item, b: place */
    MM_REQ_SORT,     /* a: kind, -1 all */
    MM_REQ_MOVE,     /* a, b: places in the bag, of one kind: changed */
    MM_REQ_TECH,     /* a: character, b: tech, c: place */
    MM_REQ_SWAP,     /* a, b: places */
    MM_REQ_FILES,    /* read the card's files */
    MM_REQ_SAVE,     /* a: file */
    MM_REQ_LOAD,     /* a: file */
    MM_REQ_BUY,      /* a: item, b: how many */
    MM_REQ_SELL,     /* a: item, b: how many */
    MM_REQ_TRAIN,    /* a: item, b: era */
    MM_REQ_RELEASE,
    MM_REQ_CLEAR,    /* on from where the page after the credits is; a: 1 the answer is No; 2: it is over */
    MM_REQ_NAME      /* a, b, c: two letters each, the first in the low half (Shift-JIS); 0: refused, empty or another's */
} MmReqKind;
typedef struct MmReq { MmReqKind kind; int a, b, c; } MmReq;

/* The game's settings (mm_config); the values are as it stores them. */
enum { MM_CFG_MODE, MM_CFG_BATTLE, MM_CFG_SPEED, MM_CFG_MESSAGES, MM_CFG_MEMORY, MM_CFG_BARS, MM_CFG_MOVEMENT, MM_CFG_MENU_MEMORY,
       MM_CFG_MOVIES, MM_CFG_DESIGN, MM_CFG_COUNT, MM_CFG_BUTTONS = MM_CFG_COUNT /* Accept, Cancel, Main Menu, Warp: 2 bits each, 0 to 3 A, B, X, Y */ };

int mm_is_open(void); /* any thread: a modern page has the window, the DS screens are not drawn */
int mm_modern(void);  /* any thread: UI Style is Modern: all that the SNES style has no page for is the DS's there */
int mm_snes(void);    /* any thread: it is SNES */
int mm_ours(void);    /* any thread: it is one of the two, whose menus and System Settings are ours */
int mm_covers(void);  /* host: System Settings is open, and drawn by the modern menus */
int mm_shown(void);   /* host: a modern page has the whole window */
/* Host thread. */
void mm_finger(int down, float x, float y); /* each frame, before mm_input: the mouse or a finger at a point of the menu, in its pixels */
int mm_back(void); /* the phone's Back, as B; 0 when it is not for the menu */
uint32_t mm_input(uint32_t keys);  /* takes the frame's keys while open; returns what the game gets */
int mm_request(MmReq r);           /* 0 while the one before is still to be done */
int mm_music(void);                /* the number of the music that plays, 0 none (in the Extras) */
int mm_busy(void);                 /* a request is still to be done (a save being written) */
int mm_result(int *value);         /* 1 once, when the last request is done */
int mm_config(int setting, int value); /* a setting of the game's changed, menu or not; 0 while the one before is still to be done */
enum { MM_SOUND_CURSOR, MM_SOUND_REFUSED, MM_SOUND_SAVED = 4, MM_SOUND_TRADE = 0x55, MM_SOUND_EQUIP = 0xb5 /* the SNES's */ };
void mm_want_letters(void);       /* what is drawn needs the letters: they are read by the next game frame if no menu had them read */
void mm_sound(int sound);          /* the game's menu sound */
void mm_draw(SDL_Renderer *ren, const SDL_Rect *area);   /* the page, over the whole window */
/* The other screen's, where both are shown: the backdrop, still, with the menu's name in the middle; black where there is
 * none. The key changes with what it draws. */
void mm_cover_draw(SDL_Renderer *ren, const SDL_Rect *area);
uint32_t mm_cover_key(void);
void mm_cover_finger(int down, float x, float y); /* a finger on it (display_cover_finger) */
void mm_vblank(void); /* game thread, once a frame: mm_config's, and the state for a Settings opened without the menu */
/* Game thread: a state load or a reboot leaves the menu (state.c). */
void mm_reset(void);
uint32_t rt_menu_door(void); /* where the game went into the menu that is open: the address a state saved in it goes on at */
void mm_title_menu(int on);
void mm_new_keep(int of_ds); /* New Game's settings: its choices kept for the other style's screen, from the DS scene's or our page */
void mm_new_put(void);       /* there, in the DS scene */  /* the next title comes up with its menu, not forming (game thread) */
void mm_black(void);         /* the game goes from one scene to the next: black until that one draws */
