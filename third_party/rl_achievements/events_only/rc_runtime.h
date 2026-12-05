/* Stands in for rcheevos' rc_runtime.h when rl_achievements.c is built for Egg of Time. Egg of Time's launcher list
 * is an events list (recomp_achievements.json): the game fires its achievements from its own code, and it gives
 * rl_ach_init no memory reader, so the SDK's memory rules never run. The SDK's own copy of rcheevos (a changed
 * one, whose peek reads a buffer) would clash with the rcheevos the RetroAchievements build links, so these do
 * nothing instead: every rule, leaderboard and rich presence script the launcher sends is refused. */
#ifndef EGG_RL_RC_RUNTIME_H
#define EGG_RL_RC_RUNTIME_H

#include <stddef.h>
#include <stdint.h>

enum {
    RC_OK = 0,
    RC_NOT_SUPPORTED = -1,
    RC_RUNTIME_EVENT_ACHIEVEMENT_TRIGGERED = 1,
    RC_RUNTIME_EVENT_ACHIEVEMENT_PROGRESS_UPDATED,
    RC_RUNTIME_EVENT_ACHIEVEMENT_DISABLED,
    RC_RUNTIME_EVENT_LBOARD_STARTED,
    RC_RUNTIME_EVENT_LBOARD_CANCELED,
    RC_RUNTIME_EVENT_LBOARD_TRIGGERED,
    RC_RUNTIME_EVENT_LBOARD_DISABLED
};

typedef struct rc_runtime_t { int unused; } rc_runtime_t;
typedef struct rc_runtime_event_t { uint32_t id; int32_t value; uint8_t type; } rc_runtime_event_t;
typedef void (*rc_runtime_event_handler_t)(const rc_runtime_event_t *e);

static inline void rc_runtime_init(rc_runtime_t *r) { (void)r; }
static inline void rc_runtime_destroy(rc_runtime_t *r) { (void)r; }
static inline int rc_runtime_activate_achievement(rc_runtime_t *r, uint32_t id, const char *t, void *l, int n) {
    (void)r, (void)id, (void)t, (void)l, (void)n;
    return RC_NOT_SUPPORTED;
}
static inline int rc_runtime_activate_lboard(rc_runtime_t *r, uint32_t id, const char *t, void *l, int n) {
    (void)r, (void)id, (void)t, (void)l, (void)n;
    return RC_NOT_SUPPORTED;
}
static inline int rc_runtime_activate_richpresence(rc_runtime_t *r, const char *s, void *l, int n) {
    (void)r, (void)s, (void)l, (void)n;
    return RC_NOT_SUPPORTED;
}
static inline void rc_runtime_deactivate_achievement(rc_runtime_t *r, uint32_t id) { (void)r, (void)id; }
static inline int rc_runtime_get_achievement_measured(const rc_runtime_t *r, uint32_t id, unsigned *v, unsigned *t) {
    (void)r, (void)id, (void)v, (void)t;
    return 0;
}
/* Never called: they run only once a rule, leaderboard or script was activated. */
#define rc_runtime_do_frame(r, handler, peek, ud, L) ((void)(r), (void)(handler), (void)(peek))
#define rc_runtime_get_richpresence(r, buf, size, peek, ud, L) ((void)(r), (void)(buf), (void)(size), (void)(peek), 0)

#endif
