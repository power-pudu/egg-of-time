/* What the modern menus know of the game: a copy of its state, taken by the game thread while it waits in the menu
 * (mm_data.c), and its text files' strings. The host thread reads only these copies. */
#pragma once

#include <stdint.h>

#include "gfx_rom.h"
#include "recomp.h"

enum MmStat { MM_ATTACK, MM_DEFENSE, MM_MDEFENSE, MM_STRENGTH, MM_MAGIC, MM_STAMINA, MM_SPEED, MM_ACCURACY, MM_EVASION, MM_STATS };
enum { MM_TRACKS = 69 /* the Music Box's */, MM_CHARACTERS = 7, MM_BAG = 347, MM_NOBODY = 0x80, MM_STOCK = 20, MM_MOST_GOLD = 9999999 };
/* An item's id: its kind in the high nibble. A member's gear: by kind. */
enum { MM_WEAPON, MM_ARMOR, MM_HELM, MM_ACCESSORY, MM_CONSUMABLE, MM_KEY_ITEM, MM_KINDS };
#define MM_KIND(item) ((item) >> 12)

typedef struct MmChar {
    int level, hp, hp_max, mp, mp_max, exp, exp_next, tp_next;
    int stat[MM_STATS], base[MM_STATS]; /* base: without what is worn */
    uint16_t gear[4]; /* by kind */
} MmChar;
enum { MM_FILE_UNREAD, MM_FILE_GOOD, MM_FILE_EMPTY, MM_FILE_NO_CARD, MM_FILE_BAD };
typedef struct MmCardFile { /* of the game card */
    int state, chapter, era, area, seconds, gold, place[9];
    MmChar ch[MM_CHARACTERS]; /* level, HP and MP only */
    uint8_t names[8][16];
} MmCardFile;
/* What has been found, a bit each, from this byte of MmData.found on. */
enum { MM_FOUND_MOVIES = 0, MM_FOUND_ART = 2, MM_FOUND_MUSIC = 6, MM_FOUND_TECHS = 0xf, MM_FOUND_ITEMS = 0x1e, MM_FOUND_ENDINGS = 0x4a, MM_FOUND_ERAS = 0x4c, MM_FOUND_BYTES = 0x4d };
/* The Arena of the Ages' monster. */
#define MM_MONSTER_AT GAME_ADDR(0x020fd770u, 0x020fd790u)
enum { MM_NO_MONSTER, MM_HOME, MM_AWAY, MM_CHANGED /* back, and what came of it: */, MM_BROUGHT = 11 /* an item */, MM_MONSTER_STATES = 14 };
enum { MM_TRAINING = 0x4014 /* the items it is trained with */, MM_TRAININGS = 8, MM_ERAS = 5, MM_TRAITS = 8 };
typedef struct MmMonster {
    int state, fresh; /* fresh: just met; it can be neither trained nor released yet */
    int kind, name, sprite, palette, element; /* name: a string of MMT_ARENA_MON; element: 4 none */
    int message; /* a string of MMT_ARENA: what came of its training or its battle, 0 nothing */
    int item, found, eras; /* found: what it brought; eras: a bit each it can go to */
    int wins, wins_now;
    int hp, hp_was, trait[MM_TRAITS], was[MM_TRAITS]; /* was: before that, -1 the same */
    struct { int name, element; } tech[3]; /* name: of MMT_ARENA_TECH, 0 none */
} MmMonster;
/* What the page after the credits is at, as the game numbers it: three things told, the questions, the saving; and the
 * Dreamseeker, told after the thirteenth ending. */
enum { MM_CLEAR_VORTEX, MM_CLEAR_ENDING, MM_CLEAR_EXTRAS, MM_CLEAR_SAVE, MM_CLEAR_OVERWRITE, MM_CLEAR_TITLE, MM_CLEAR_SAVING, MM_CLEAR_SAVED, MM_CLEAR_OVER = 0xb, MM_CLEAR_FAILED, MM_CLEAR_SWORD };
typedef struct MmData {
    MmChar ch[MM_CHARACTERS];
    int place[9];     /* the character in each place (0 to 2 the party), -1 nobody */
    uint8_t fixed[9]; /* the story keeps them there */
    int members;      /* how many there are */
    struct { uint16_t item; uint8_t count; } bag[MM_BAG];
    int gold, seconds, location, can_save, number, forced; /* number: the menu the game asked for; forced: a story's party change */
    int design, language, era, area; /* era: a string of the menu's texts, area: of the map's; -1 none */
    uint8_t techs[40], config[16], seen[38]; /* seen: a bit a monster, those met */
    uint8_t found[MM_FOUND_BYTES], met; /* what the Extras show (MM_FOUND_*); met: the members, from the top bit */
    MmCardFile file[3]; /* as mm_game.c last read them */
    int last_file;
    uint16_t stock[MM_STOCK]; /* what the shop sells, a 0 after the last */
    MmMonster monster;        /* in the Arena */
    struct { int state, no /* the answer chosen */, ending, count, error /* a string of MMT_START */, members, member[3]; } clear; /* after the credits */
    int rate;                 /* its prices, in 256ths */
    int mode, level, again; /* the title: its entry chosen (the game's number); 1 files are saved, 2 a game was completed; open on its menu. Name entry: who, 7 the Epoch; the language, as the game stores it; 1 it has wings, | 2 the name is the default one */
} MmData;

/* Game thread. */
extern struct MmFront { int number, mode, level, again; } mm_front; /* the menu open: into the snapshots */
enum { MM_CLEAR_AT = 0x37c0 }; /* of the object of the scene after the credits (mm_front.level): the ending, 1 whether it is the first
                                * time, 2 what it is at, 3 what comes next, 6 the answer, 8 1: to the Save menu, 9 1: saved, 0xa, 0xb the count */
int mm_name_read(void);              /* name entry's letters and default names, from the ROM; 0: not as expected */
const uint8_t *mm_name_default(int language, int c); /* 0 Japanese, 1 the others, 2 French; 16 bytes, Shift-JIS, as the next */
int mm_monster_name(int kind);       /* a string of MMT_ARENA_MON */
const MmData *mm_snapshot(CPU *cpu); /* a new copy of the state, and of the texts when their language changed */
void mm_refresh(void);               /* only what Settings and the battles need (the settings, the names, the texts), at any moment: no routine of the game is called */
void mm_file_read(int i, int state, uint32_t at); /* file i, read to `at`: into the next snapshots */
/* Host thread. */
const MmData *mm_data(void); /* the latest copy, the same until the next call */
const GfxFont *mm_font(void);
uint16_t mm_name_key(int page, int i); /* letter i of the ten by five: the Japanese pages, two a tab, then the others' three */
const uint32_t *mm_name_letter(uint16_t c);
const uint8_t *mm_name_given(int c); /* 7: the Epoch's */
int mm_texts_old(void); /* game thread: a Steam language was chosen since they were read */
/* The big font, from the ROM in memory: for the start-up's screens, before the game runs. mm_font_drop: the ROM's files are
 * about to change (mods); without it the letters are the runtime's own (ui_font.h). */
void mm_font_load(void);
void mm_font_drop(void);
int mm_ready(void); /* there is a copy, and the texts */

/* The game's text files. */
enum MmFile { MMT_MENU, MMT_MAP, MMT_ITEM, MMT_ITEM_MES, MMT_ITEM_SUB, MMT_ITEM_MES2, MMT_TECH, MMT_TECH_MES, MMT_MON, MMT_MON_SPOT, MMT_MON_TECH, MMT_START, MMT_CHAPTER, MMT_ZUKAN, MMT_SYSTEM, MMT_BATTLE, MMT_FOE, MMT_ARENA, MMT_ARENA_MON, MMT_ARENA_TECH,
               MMT_EXTRA, MMT_EXTRA_ENDING, MMT_EXTRA_ART, MMT_EXTRA_ITEM, MMT_EXTRA_FROM, MMT_BGM, MMT_FILES };
enum { MMT_CAP = 256 }; /* the longest string of these files has 233 */
/* A letter: a glyph of the big font, MMT_CHAR + a character it lacks, or a control code of the game's text
 * (MMT_BREAK a line break). 0 is a letter of the font: MMT_END ends a text. */
#define MMT_CHAR 0x1000000u
#define MMT_BREAK 0x2000000u
#define MMT_CODE 0x4000000u /* + another control code */
#define MMT_END 0xffffffffu
/* String s of a file in the game's language, the names the player gave put in: the last eight stay readable at once. */
const uint32_t *mm_text(int file, int s);
const uint32_t *mm_menu_text(int s); /* of MMT_MENU, in the port's words where a Steam copy lacks it */
const uint32_t *mm_words(const char *utf8); /* the same for the port's own words, as they are */
uint32_t mm_letter(uint32_t c);             /* a character's */
const uint32_t *mm_char_name(int c);
const uint32_t *mm_file_name(int file, int c); /* as the file calls them */
int mm_item_string(int item); /* its string in those files: all the items in one row */
const uint32_t *mm_item_name(int item);
const uint32_t *mm_item_line(int item);     /* the footer's */
const uint32_t *mm_tech_name(int id);       /* a space after the star of the magic ones */
const uint32_t *mm_tech_plain(int id);      /* without it */
const uint32_t *mm_item_effect(int item);   /* what a piece of gear does, a line each */
const uint32_t *mm_letters(const uint32_t *t); /* without the control codes; line breaks as spaces */
const uint32_t *mm_after_colon(const uint32_t *t); /* "Equipment: Change..." from "Change" */
