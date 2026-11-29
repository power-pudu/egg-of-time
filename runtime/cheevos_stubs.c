/* Built instead of cheevos.c without RetroAchievements (EGG_RETROACHIEVEMENTS=OFF): always logged out, so Egg of
 * Time's own achievements (local_achievements.c) run. */
#include <stddef.h>

#include "cheevos.h"

void cheevos_init(void) {}
void cheevos_frame(void) {}
void cheevos_reset(void) {}
void cheevos_poll(void) {}
int cheevos_state(void) { return CHEEVOS_LOGGED_OUT; }
const char *cheevos_user(void) { return ""; }
void cheevos_login(const char *user, const char *password) { (void)user, (void)password; }
void cheevos_logout(void) {}
int cheevos_list(const CheevosItem **items) {
    *items = NULL;
    return 0;
}
const uint32_t *cheevos_badge(const char *image_url) {
    (void)image_url;
    return NULL;
}
