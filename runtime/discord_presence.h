/* Discord showing what the player is doing in the game (discord_presence.c). */
#pragma once

/* Game thread, each frame: with Discord status on, posts the area, era, party and play time when they change. */
void dp_frame(void);
