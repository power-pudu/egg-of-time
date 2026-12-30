/* Built instead of movie.c, music.c and sound_mod.c without FFmpeg (EGG_MEDIA=OFF): no movie, music or sound mods;
 * the game's own cutscenes, music and sounds play. */
#include <math.h>

#include "dispatch.h"
#include "movie.h"
#include "rt.h"
#include "sdat.h"
#include "sound.h"

int movie_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    (void)ren, (void)area;
    return 0;
}
/* The game's movie players (overrides.txt): the originals, marked as playing (movie_running). */
static SDL_AtomicInt game_playing;
int movie_running(void) { return SDL_GetAtomicInt(&game_playing); }
void movie_reset(void) { SDL_SetAtomicInt(&game_playing, 0); }
void rt_movie_play(CPU *cpu) {
    SDL_SetAtomicInt(&game_playing, 1);
    rt_call_wrapped(cpu, "ov017", 0x02198d20u);
    SDL_SetAtomicInt(&game_playing, 0);
}
void rt_movie_play_scene(CPU *cpu) {
    movie_theater_start();
    SDL_SetAtomicInt(&game_playing, 1);
    rt_call_wrapped(cpu, "ov017", 0x02198da0u);
    SDL_SetAtomicInt(&game_playing, 0);
}

/* Without media nothing is replaced, but which players play a BGM is still known (the ROM's sound archive names
 * them): Fast forward music at Normal speed keeps those at their pitch (snd.c). Without it, nothing was a BGM and
 * the music sped up whatever the setting (Android). */
static int is_bgm[16];
void music_prepare(int pno, uint32_t seq_data, uint32_t bank) {
    (void)bank;
    if (pno < 0 || pno >= 16) return;
    const SdatSeq *found[1];
    is_bgm[pno] = sdat_identify(seq_data, NULL, 0, -1, sdat_asked_number(pno), found, 1) && !sdat_is_effect(found[0]);
}
void music_stop(int pno) { (void)pno; }
void music_end(int pno) { (void)pno; }
void music_reset(void) {}
int music_replaced(int pno) { (void)pno; return 0; }
int music_is_bgm(int pno) { return pno >= 0 && pno < 16 && is_bgm[pno]; }
void music_player(int pno, int running, int db) { (void)pno, (void)running, (void)db; }
void music_mix(float *out, uint32_t frames, int speed, int effect_speed, float music_gain, float effects_gain) {
    (void)out, (void)frames, (void)speed, (void)effect_speed, (void)music_gain, (void)effects_gain;
}
int music_loop_check(const char *seq, struct SteamTrack *t, int64_t *landed) { (void)seq, (void)t, (void)landed; return 0; }
double music_open_cost(const char *seq, struct SteamTrack *t) { (void)seq, (void)t; return 0; }
void music_identify_check(int *by_samples, int *by_number, int *wrong) { *by_samples = *by_number = *wrong = 0; }
float sound_loudness(const float *stereo, uint32_t frames) { (void)stereo, (void)frames; return NAN; }
float music_track_loudness(const char *seq, struct SteamTrack *t) { (void)seq, (void)t; return NAN; }

int sound_mod_sample(uint32_t arc, int index, double rate, uint32_t samples, uint32_t loop_start, int loops, double *mod_rate) {
    (void)arc, (void)index, (void)rate, (void)samples, (void)loop_start, (void)loops, (void)mod_rate;
    return 0;
}
int sound_mod_arc_has_files(int arc) { (void)arc; return 0; }
int sound_mod_identify_arc(uint32_t addr) { (void)addr; return -1; }
const int16_t *sound_mod_data(int mod, uint32_t *len, int32_t *loop) { (void)mod, (void)len, (void)loop; return NULL; }
