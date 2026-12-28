/* The SNES version's attract mode on the title (attract.c): the demo's rooms and scripts are in the DS game's files, but
 * the DS game never goes there. */
#pragma once

void attract_ask(void);     /* any thread: the front end leaves for the demo in place of its next movie */
int attract_asked(void);    /* game thread, for the front end: taken once */
int attract_running(void);  /* any thread: from its start until the title is back */
void attract_leave(void);   /* any thread: ends it, back to the title */
int attract_back(int *menu); /* game thread, for the front end: it comes back from the demo; menu: a button ended it */
void attract_frame(void);   /* game thread, each VBlank */

/* attract_data.c */
int attract_step(int left, int step); /* the step the hub plays as it comes up: left, the one it named as it was left
                                       * (0 the first time), step what its flag byte holds now; -1: the demo is over */
