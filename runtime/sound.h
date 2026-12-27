/* Sound: the ARM7's 16 hardware channels (spu.c) and the SND driver that runs on them (snd.c). */
#pragma once

#include "rt.h"

#define SPU_CHANNELS 16
#define SPU_RATE 48000 /* output sample rate */
#define SPU_CLOCK 16756991.0 /* channel timers count at half the bus clock */

enum { SPU_PCM8, SPU_PCM16, SPU_ADPCM, SPU_PSG }; /* SPU_PSG: square wave on 8-13, noise on 14-15 */
enum { SPU_LOOP_MANUAL, SPU_LOOP_REPEAT, SPU_LOOP_ONESHOT };

typedef struct SpuChannel {
    int active;
    int format, repeat;
    uint32_t addr;                /* sample data */
    uint32_t loop_start, loop_len; /* bytes; playback covers loop_start + loop_len, then repeats loop_len */
    uint32_t timer;               /* clock cycles per sample (hardware register value is 0x10000 - timer) */
    float volume;                 /* linear, 0-1 */
    int pan;                      /* 0 (left) - 127 (right) */
    int duty;                     /* PSG: high for duty + 1 of 8 steps */
    /* playback state (spu.c) */
    double pos;
    uint32_t adpcm_n;             /* nibbles decoded */
    int adpcm_val, adpcm_prev, adpcm_index, loop_val, loop_index;
    uint32_t lfsr;
} SpuChannel;

extern SpuChannel spu_ch[SPU_CHANNELS];
extern float spu_master; /* master volume, 0-1 */

/* A sample mod playing on a channel instead of its data (sound_mod.c). Kept apart from SpuChannel, out of save
 * states (their layout stays): a state loads with none. */
typedef struct SpuMod {
    int id;      /* the mod's id + 1, 0: none */
    double rate; /* its rate over the replaced sample's */
} SpuMod;
extern SpuMod spu_mod[SPU_CHANNELS];

void spu_open_output(void);    /* host thread, once at startup */
void spu_reset(void);
double spu_queued(void);       /* seconds of output not played yet */
void spu_start(int ch);        /* key on: restart playback with the channel's current settings */
/* Game thread: mix this much output (host time) and queue it. Fast forward: channels play `speed` times faster
 * (higher), except those in `normal`; the music mods play music_speed times faster. Channels in `music` and the music
 * mods are scaled by music_gain, the others and the effect mods by effects_gain (0: silent, still played). */
void spu_render(double seconds, int speed, uint16_t normal, uint16_t music, float music_gain, float effects_gain,
                int music_speed);

void snd_reset(void);
void snd_command_list(uint32_t list); /* ARM9 -> ARM7 SOUND message: linked list of SNDCommand */
void snd_update(uint64_t now);        /* driver frames, alarms and audio output up to now */
int snd_music_ms(void);               /* any thread: how far into its music the player hears, 0 before it starts */

/* Music and sound effect mods (music.c): replacement files for the game's music and effect sequences. Game
 * thread. */
void music_prepare(int pno, uint32_t seq_data, uint32_t bank); /* a player loaded the sequence whose data is at seq_data, with the bank at `bank` */
void music_stop(int pno);                       /* the player stopped */
void music_end(int pno);                        /* its sequence ended by itself (an effect's file plays on) */
void music_reset(void);                         /* the driver reset or a state loaded: effects playing on stop */
int music_waits(int pno);                       /* its replacement is not ready yet: silent */
int music_replaced(int pno);                    /* the player's sequence is replaced: mute it */
int music_is_bgm(int pno);                      /* the player's sequence is one of the archive's BGM_* */
void music_player(int pno, int running, int db); /* every driver frame: playing (not paused), volume in 0.1 dB */
/* Adds the replacements to float stereo output at SPU_RATE, the music's `speed` and the effects' effect_speed (1
 * or 2) times faster, each scaled by its gain (0: silent, still played so they end on time). */
void music_mix(float *out, uint32_t frames, int speed, int effect_speed, float music_gain, float effects_gain);
/* EGG_STEAMMUSIC_CHECK: plays a Steam track (seq, its reference t, given up) as music_mix would, seeks to its loop
 * start and reads one packet: 1 when the packet starts within a block (1024 samples) before the loop start, and
 * *landed its first sample; 0 when the seek failed or landed elsewhere. */
struct SteamTrack;
int music_loop_check(const char *seq, struct SteamTrack *t, int64_t *landed);
/* EGG_STEAMMUSIC_CHECK: what opening and closing a Steam effect's source costs the game thread (microseconds). */
double music_open_cost(const char *seq, struct SteamTrack *t);
/* EGG_STEAMMUSIC_CHECK: which effect each DS effect is taken for when the game asks for it (its data, samples and
 * number); logs those taken for another, and counts: effects that share data told apart by their samples, those the
 * same archive entry on the DS told apart by the number only, and wrong ones. */
void music_identify_check(int *by_samples, int *by_number, int *wrong);

/* Effect loudness, for levelling the Steam release's effects to the DS's (any thread). An effect is heard for at most
 * SOUND_LOUDNESS_MAX_S (one that loops runs that long). */
#define SOUND_LOUDNESS_MAX_S 10
/* The loudest 50 ms of float stereo at SPU_RATE: mean square in dB of full scale; NAN if silent. */
float sound_loudness(const float *stereo, uint32_t frames);
/* Steam effect seq (t, kept by the effects store) as music_mix plays it at full level, before its gain. */
float music_track_loudness(const char *seq, struct SteamTrack *t);

/* Sample mods (sound_mod.c): replacement files for single waves of the archive's wave archives. Game thread. */
/* The mod for wave `index` of the wave archive at `arc` in game memory, of `rate` Hz, looping from loop_start (of
 * `samples`; loops 0: once): its id + 1 (0: none), and its rate over the wave's. */
int sound_mod_sample(uint32_t arc, int index, double rate, uint32_t samples, uint32_t loop_start, int loops, double *mod_rate);
/* With Mods on: the player has sample files for the archive's wave archive `arc` (its index in sdat_wave_arcs). */
int sound_mod_arc_has_files(int arc);
/* The wave archive at addr in game memory (its index in sdat_wave_arcs), or -1. */
int sound_mod_identify_arc(uint32_t addr);
/* A sample mod's 16-bit mono data, its length and loop start (samples; loop < 0: once), or NULL. */
const int16_t *sound_mod_data(int mod, uint32_t *len, int32_t *loop);
