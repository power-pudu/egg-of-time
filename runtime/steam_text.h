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
/* Each frame (VBlank, game thread): a Steam language chosen in System Settings is served at once, and the game's
 * copies of the text files in RAM rewritten (the files are served with room for any language while a Steam copy is
 * connected). Text already drawn keeps its language until the game draws it again. */
void st_frame(void);
/* Powering the game on again (System Settings' restart), the game stopped: serves the language now chosen. */
void st_power_on(void);
/* The Steam language served (a code of the copy's Localize folders), "" the game's own text. */
const char *st_served(void);
/* The bytes text file `path` (msg/big/mesk3.msg...) serves now, the language's or the ROM's; NULL if none. Game thread,
 * or before the game starts. */
const uint8_t *st_file_bytes(const char *path, uint32_t *size);
