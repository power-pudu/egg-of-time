/* The game's text from the player's Steam copy, in the language chosen (steam_text.c). */
#pragma once

#include <stdint.h>

/* EGG_STEAMTEXT_CHECK=1: checks the text codec against the ROM (and the Steam copy, when found), prints the counts
 * and exits. Called once the ROM is loaded, before the game starts. */
void st_check(void);

/* Before the game starts, once the ROM and the graphics mods are in: notes the game's text files and serves the
 * language the settings ask for (the rebuilt files replace the ROM's in its file table). A change of the settings
 * applies at once while a Steam copy is connected (st_frame), else when the game boots again (st_power_on). */
void st_init(void);
/* Each frame (VBlank, game thread): a Steam language chosen in System Settings is served at once, with the game's
 * copy of the file table in RAM; its copies of the text files in RAM are moved to the new text at the next safe point
 * (st_safe_point). Text already drawn keeps its language until the game draws it again. */
void st_frame(void);
/* The game's main thread where it runs no other code (patches.c): the copies of the text files in RAM the game's
 * buffers hold get blocks of the game's heap with the new text, and the old blocks are freed once no text reader
 * moves through them. */
struct CPU;
void st_safe_point(struct CPU *cpu);
/* Powering the game on again (System Settings' restart), the game stopped: serves the language now chosen. */
void st_power_on(void);
/* The Steam language served (a code of the copy's Localize folders), "" the game's own text. */
const char *st_served(void);
/* Line `line` of the Steam copy's Localize/<language served>/msg/<base>.txt (map, menu, player...), as the copy has it
 * (UTF-8, tags such as <NAME_CRO> and the \ line break kept), its key left out; 0 and "" with no Steam language served.
 * Game thread. The last few files read are kept. */
int st_line(const char *base, int line, char *out, size_t cap);
/* The bytes text file `path` (msg/big/mesk3.msg...) serves now, the language's or the ROM's; NULL if none. Game thread,
 * or before the game starts. */
const uint8_t *st_file_bytes(const char *path, uint32_t *size);
