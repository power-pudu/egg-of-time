/* The Steam release's music and sound effects, read from the player's own copy (steam_music.c). */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct SteamTrack {
    const uint8_t *data;          /* in memory: an HCA file, unmasked, or (pcm) 16-bit little-endian samples */
    size_t len;
    int pcm;                      /* data is PCM: 48000 Hz mono */
    int64_t loop_start, loop_end; /* in samples as FFmpeg decodes the file, end exclusive; loop_end < 0: plays once */
    float gain;                   /* an effect's: to the DS's loudness for it (0: not measured) */
} SteamTrack;

/* Any thread: the copy has a version of the sequence named seq ("BGM_30": Sound/BGM/BGM_30.sab). */
int steam_music_has(const char *seq);
/* Game thread, never waits: 1 and *out (a reference, for steam_music_release) once the track is unpacked; 0 while
 * it is being unpacked (asking starts that); -1 when the copy has none or it is damaged. */
int steam_music_get(const char *seq, SteamTrack **out);
void steam_music_release(SteamTrack *t);

/* Game thread, never waits: 1 and *out when the copy's sound effect seq ("SE_0A3": Sound/SE/SE_0A3.sab) is in
 * memory (kept for the program's life: releasing it does nothing); 0 while the effects are being unpacked (the first
 * call starts unpacking all of them); -1 when the copy has none or it is damaged. */
int steam_sound_get(const char *seq, SteamTrack **out);

/* EGG_STEAMMUSIC_CHECK=1: unpacks every track and effect the copy has, logs each and exits (main thread, at start). */
void steam_music_check(void);
