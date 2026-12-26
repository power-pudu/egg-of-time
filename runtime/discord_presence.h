/* Discord showing what the player is doing in the game (discord_presence.c). */
#pragma once

/* Game thread, each frame: with Discord status on, posts the area, era, party and play time when they change. */
void dp_frame(void);

/* The party's character in slot 0-2 (0 Crono ... 6 Magus), -1 none: the live party (any thread). */
int game_party(int slot);
/* A location's names: the numbers of its era's string in msg/big/menu.msg and its area's in msg/big/map.msg, -1 none; 0 if
 * not known. Game thread. */
int location_strings(int location, int *era, int *area);
int location_chapter(int story); /* ev_title.msg's string: the chapter at that count of the story */
