/* Discord showing what the player is doing in the game (discord_presence.c). */
#pragma once

/* Game thread, each frame: with Discord status on, posts the area, era, party and play time when they change. */
void dp_frame(void);

/* The party's character in slot 0-2 (0 Crono ... 6 Magus), -1 none: the live party (any thread). */
int game_party(int slot);
